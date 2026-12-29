package mcunreal;

import com.mojang.authlib.GameProfile;
import com.mojang.logging.LogUtils;
import com.mojang.serialization.Dynamic;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.function.BooleanSupplier;
import net.minecraft.*;
import net.minecraft.commands.*;
import net.minecraft.core.*;
import net.minecraft.core.registries.*;
import net.minecraft.nbt.*;
import net.minecraft.network.Connection;
import net.minecraft.network.chat.Component;
import net.minecraft.network.protocol.game.ClientboundLowDiskSpaceWarningPacket;
import net.minecraft.resources.Identifier;
import net.minecraft.server.*;
import net.minecraft.server.dedicated.DedicatedServerProperties;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.server.level.progress.*;
import net.minecraft.server.network.CommonListenerCookie;
import net.minecraft.server.notifications.NotificationManager;
import net.minecraft.server.packs.repository.*;
import net.minecraft.server.permissions.*;
import net.minecraft.server.players.*;
import net.minecraft.server.rcon.RconConsoleSource;
import net.minecraft.stats.Stats;
import net.minecraft.util.*;
import net.minecraft.util.datafix.DataFixers;
import net.minecraft.util.debugchart.SampleLogger;
import net.minecraft.util.profiling.*;
import net.minecraft.util.worldupdate.UpgradeProgress;
import net.minecraft.world.flag.FeatureFlags;
import net.minecraft.world.level.*;
import net.minecraft.world.level.chunk.storage.RegionStorageInfo;
import net.minecraft.world.level.dimension.LevelStem;
import net.minecraft.world.level.gamerules.*;
import net.minecraft.world.level.levelgen.*;
import net.minecraft.world.level.storage.*;
import org.jspecify.annotations.Nullable;
import org.slf4j.Logger;

/**
 * The server of the player's own worlds: Minecraft's own server code (the official 26.4.1 server jar) run the way the Java client runs it, that is a port of
 * net.minecraft.client.server.IntegratedServer. What that class asks the client directly (paused, options) comes over the console link instead (ConsoleLink).
 * Started in the folder that holds the worlds; reads server.properties there: the vanilla names for a new world, and mcunreal-* for the rest (Settings).
 */
public final class OwnServer extends MinecraftServer {
	static final Logger LOGGER = LogUtils.getLogger();

	/** What the client knows and the integrated server reads from it. */
	static final class Settings {
		final DedicatedServerProperties vanilla; final Properties raw;
		final String owner; final @Nullable UUID ownerId; final boolean online, services, stopWithInput; final @Nullable Boolean allowCommands; final String name;
		volatile int viewDistance, simulationDistance; volatile double entityScaling; volatile boolean syncWrites;

		Settings(Path file) throws IOException {
			this.raw = new Properties(); try (Reader r = Files.newBufferedReader(file, StandardCharsets.UTF_8)) { this.raw.load(r); }
			this.vanilla = new DedicatedServerProperties(this.raw); // only read, never written back
			this.owner = this.raw.getProperty("mcunreal-owner", "Player"); String id = this.raw.getProperty("mcunreal-owner-id", ""); this.ownerId = id.isEmpty() ? null : UUID.fromString(id);
			this.online = this.vanilla.onlineMode; this.services = this.bool("mcunreal-services", true); this.stopWithInput = this.bool("mcunreal-stop-with-input", false);
			String commands = this.raw.getProperty("mcunreal-allow-commands", ""); this.allowCommands = commands.isEmpty() ? null : Boolean.valueOf(commands);
			this.name = this.raw.getProperty("mcunreal-level-display-name", "");
			this.viewDistance = this.vanilla.viewDistance.get(); this.simulationDistance = this.vanilla.simulationDistance.get(); this.syncWrites = this.vanilla.syncChunkWrites;
			this.entityScaling = Double.parseDouble(this.raw.getProperty("mcunreal-entity-distance-scaling", "1.0"));
		}

		boolean bool(String key, boolean other) { return Boolean.parseBoolean(this.raw.getProperty(key, Boolean.toString(other))); }

		GameProfile profile() { return this.ownerId == null ? UUIDUtil.createOfflineProfile(this.owner) : new GameProfile(this.ownerId, this.owner); }
	}

	final Settings settings;
	private final ConsoleLink link;
	private final RconConsoleSource console = new RconConsoleSource(this);
	private final F3Values f3 = new F3Values(this);
	private final FarChunks far = new FarChunks(this);
	volatile boolean clientPaused = false; // Minecraft.isPaused()
	private boolean paused = true;
	private int publishedPort = -1;
	private @Nullable LanServerPinger lanPinger;
	private @Nullable UUID uuid;
	private int previousSimulationDistance = 0;
	private long tickBegan;
	private volatile MultiplayerScope multiplayerScope = MultiplayerScope.OFF;
	private volatile boolean guestCommandAccess = false;
	private volatile boolean forceGameMode = true;
	private volatile boolean savingNow = false;

	OwnServer(Thread thread, LevelStorageSource.LevelStorageAccess access, PackRepository packs, WorldStem stem, Optional<GameRules> rules, Settings settings, Services services, ConsoleLink link) {
		super(thread, access, packs, stem, rules, Proxy.NO_PROXY, DataFixers.getDataFixer(), services, LoggingLevelLoadListener.forSingleplayer(), false, new NotificationManager(), DEFAULT_MIN_REKEY_TIME_MS);
		this.settings = settings; this.link = link;
		this.setSingleplayerProfile(settings.profile());
		this.setPlayerList(new OwnPlayerList(this));
	}

	/** IntegratedPlayerList. */
	private static final class OwnPlayerList extends PlayerList {
		private final OwnServer server;

		OwnPlayerList(OwnServer server) { super(server, server.registries(), server.playerDataStorage, server.notificationManager()); this.server = server; this.setViewDistance(10); }

		@Override
		public Component canPlayerLogin(SocketAddress address, NameAndId who) {
			return this.server.isSingleplayerOwner(who) && this.getPlayerByName(who.name()) != null ? Component.translatable("multiplayer.disconnect.name_taken") : super.canPlayerLogin(address, who);
		}

		@Override
		public void placeNewPlayer(Connection connection, ServerPlayer player, CommonListenerCookie cookie) {
			boolean owner = this.server.isSingleplayerOwner(player.nameAndId());
			if (owner) { this.server.uuid = player.getUUID(); this.server.f3.attach(connection, player.getUUID()); } // ClientPacketListener.java:480-482 setUUID
			super.placeNewPlayer(connection, player, cookie);
		}
	}

	@Override
	protected boolean initServer() throws IOException {
		LOGGER.info("Starting integrated minecraft server version {}", SharedConstants.getCurrentVersion().name());
		this.setUsesAuthentication(this.settings.online); // Java: always true, for its guests; the owner is let in by his name before that is asked (ServerLoginPacketListenerImpl.handleHello)
		long start = Util.getNanos();
		if (this.settings.allowCommands != null && this.settings.allowCommands != this.getWorldData().isAllowCommands()) this.getWorldData().setAllowCommands(this.settings.allowCommands);
		this.loadLevel();
		GameProfile host = this.getSingleplayerProfile();
		String levelName = this.getWorldData().getLevelName();
		this.setMotd(host != null ? host.name() + " - " + levelName : levelName);
		this.saveEverything(false, true, true);
		this.setPort(this.settings.vanilla.serverPort);
		try { this.listenForOwner(); } // Java's client comes over a memory channel, ours over this computer's own address
		catch (Exception e) { LOGGER.warn("**** FAILED TO BIND TO PORT!"); LOGGER.warn("The exception was: {}", e.toString()); return false; }
		this.link.ready(this);
		LOGGER.info("Done ({})! For help, type \"help\"", String.format(Locale.ROOT, "%.3fs", (Util.getNanos() - start) / 1.0E9)); // the client waits for this line
		return true;
	}

	private void listenForOwner() throws IOException { this.getConnection().startTcpServerListener(InetAddress.getByName("127.0.0.1"), this.settings.vanilla.serverPort); }

	@Override
	public boolean isPaused() { return this.paused; }

	@Override
	protected void tickServer(BooleanSupplier haveTime) { // IntegratedServer.java:145-185
		this.tickBegan = System.nanoTime();
		boolean wasPaused = this.paused;
		this.paused = this.clientPaused && !this.isPublished() || this.getPlayerList().getPlayers().isEmpty(); // Minecraft.isPaused is never true while the world is published (Minecraft.java:1304-1308)
		ProfilerFiller profiler = Profiler.get();
		if (!wasPaused && this.paused) {
			profiler.push("autoSave");
			LOGGER.info("Saving and pausing game...");
			this.saveEverything(false, false, false);
			profiler.pop();
		}

		if (this.paused) {
			this.tickPaused();
		} else {
			if (wasPaused) this.forceGameTimeSynchronization();
			long began = this.tickBegan; long[] late = {0L}; // chunks are put away only in the first 20 ms of a tick, or for 3 ms when the game itself took longer: Java goes on until the next tick is due, and with 128 chunks there is always something to put away
			super.tickServer(() -> { long now = System.nanoTime(); if (now - began < 20_000_000L) return haveTime.getAsBoolean(); if (late[0] == 0L) late[0] = now + 3_000_000L; return now < late[0]; });
			int viewDistance = Math.max(2, this.settings.viewDistance);
			if (viewDistance != this.getPlayerList().getViewDistance()) {
				LOGGER.info("Changing view distance to {}, from {}", viewDistance, this.getPlayerList().getViewDistance());
				this.getPlayerList().setViewDistance(viewDistance);
			}
			int simulationDistance = Math.max(2, this.settings.simulationDistance);
			if (simulationDistance != this.previousSimulationDistance) {
				LOGGER.info("Changing simulation distance to {}, from {}", simulationDistance, this.previousSimulationDistance);
				this.getPlayerList().setSimulationDistance(simulationDistance);
				this.previousSimulationDistance = simulationDistance;
			}
		}
		this.f3.tick();
		this.far.tick(this.uuid, this.tickBegan);
		this.pushState();
	}

	private void tickPaused() {
		this.tickConnection();
		for (ServerPlayer player : this.getPlayerList().getPlayers()) player.awardStat(Stats.TOTAL_WORLD_TIME);
	}

	@Override
	public boolean saveEverything(boolean silent, boolean flush, boolean force) {
		this.savingNow = true; this.pushState(); // isCurrentlySaving, for the client's saving sign
		this.far.hide(); // in every pause, every five minutes and at the end: only what was played in
		try { return super.saveEverything(silent, flush, force); } finally { this.far.show(); this.savingNow = false; this.pushState(); }
	}

	// ------------------------------------------------------------------ the console link

	/** Everything the client's screens read from its integrated server. */
	String state() {
		LevelData data = this.getWorldData().overworldData();
		return "@state paused=" + bit(this.paused) + " saving=" + bit(this.savingNow) + " lan=" + bit(this.isPublished()) + " port=" + this.publishedPort + " commands=" + bit(this.getWorldData().isAllowCommands())
			+ " guests=" + bit(this.guestCommandAccess) + " force=" + bit(this.forceGameMode) + " mode=" + this.getDefaultGameType().getId() + " difficulty=" + this.getWorldData().getDifficulty().getId() + " locked=" + bit(data.isDifficultyLocked())
			+ " hardcore=" + bit(this.isHardcore()) + " view=" + this.settings.viewDistance + " sim=" + this.settings.simulationDistance + " far=" + this.far.wanted() + " motd=" + URLEncoder.encode(String.valueOf(this.getMotd()), StandardCharsets.UTF_8);
	}

	private static int bit(boolean b) { return b ? 1 : 0; }

	void pushState() { if (this.isReady() || this.savingNow) this.link.push(this.state()); }

	/** One line of the console or of the link; the "@" words are what the client calls on its IntegratedServer. */
	String command(String line) {
		line = line.trim(); if (line.startsWith("/")) line = line.substring(1);
		String[] w = line.split(" ");
		try {
			switch (w[0]) {
				case "@pause" -> { this.clientPaused = w[1].equals("1"); return "ok"; }
				case "@options" -> { this.settings.viewDistance = Integer.parseInt(w[1]); this.settings.simulationDistance = Integer.parseInt(w[2]); this.settings.entityScaling = Double.parseDouble(w[3]); this.settings.syncWrites = w[4].equals("1"); return "ok"; }
				case "@state" -> { return this.state(); }
				case "@far" -> { if (w.length > 1) { if (w[1].equals("again")) this.far.again(); else if (w[1].equals("need")) this.far.need(w); else this.far.want(Integer.parseInt(w[1])); } return this.far.state(); }
				case "@commands" -> { return this.call(() -> this.setWorldAllowCommands(w[1].equals("1"))); }
				case "@guests" -> { return this.call(() -> this.setGuestCommandAccess(w[1].equals("1"))); }
				case "@force" -> { return this.call(() -> this.setForceGameMode(w[1].equals("1"))); }
				case "@mode" -> { return this.call(() -> this.setWorldGameType(GameType.byId(Integer.parseInt(w[1])))); }
				case "@ownmode" -> { return this.call(() -> this.setPersonalGameType(GameType.byId(Integer.parseInt(w[1])))); }
				case "@publish" -> { boolean[] done = new boolean[1]; this.call(() -> done[0] = this.publishServer(MultiplayerScope.LAN, Integer.parseInt(w[1]))); return done[0] ? "published " + this.publishedPort : "failed"; }
				case "@unpublish" -> { boolean[] done = new boolean[1]; this.call(() -> done[0] = this.unpublishServer()); return done[0] ? "unpublished" : "failed"; }
				// Java's client has neither these commands nor a console; the client's shutdown and the tests use them
				case "stop" -> { this.halt(false); return "Stopping the server"; }
				case "save-all" -> { boolean flush = w.length > 1 && w[1].equals("flush"); return this.call(() -> this.saveEverything(false, flush, true), "Saved the game"); }
				default -> {
					String text = line; String[] out = new String[1];
					this.executeBlocking(() -> { this.console.prepareForCommand(); this.getCommands().performPrefixedCommand(this.console.createCommandSourceStack(), text); out[0] = this.console.getCommandResponse(); });
					return out[0];
				}
			}
		} catch (RuntimeException e) { LOGGER.warn("Console: '{}' failed", line, e); return "Error executing: " + line + " (" + e.getMessage() + ")"; }
	}

	private String call(Runnable what) { return this.call(what, "ok"); }

	private String call(Runnable what, String answer) { this.executeBlocking(what); this.pushState(); return answer; }

	// ------------------------------------------------------------------ IntegratedServer.java:226-500

	@Override public boolean shouldRconBroadcast() { return false; } // Java: true, but its client has no console; here it would write the client's own calls into the chat
	@Override public boolean shouldInformAdmins() { return true; }
	@Override public boolean isDedicatedServer() { return false; }
	@Override public int getRateLimitPacketsPerSecond() { return 0; }
	@Override public int getCommandSpamThresholdSeconds() { return 0; }
	@Override public int getChatSpamThresholdSeconds() { return 0; }
	@Override public boolean useNativeTransport() { return true; }
	@Override protected SampleLogger getTickTimeLogger() { return this.f3.tickTimes; }
	@Override public boolean isTickTimeLoggingEnabled() { return true; }
	@Override public int getMaxPlayers() { return 8; }
	@Override public LevelBasedPermissionSet operatorUserPermissions() { return LevelBasedPermissionSet.GAMEMASTER; }
	@Override public LevelBasedPermissionSet getFunctionCompilationPermissions() { return LevelBasedPermissionSet.GAMEMASTER; }
	@Override public int getScaledTrackingDistance(int baseRange) { return (int) (this.settings.entityScaling * baseRange); }
	@Override public boolean forceSynchronousWrites() { return this.settings.syncWrites && !Boolean.getBoolean("mcunreal.far"); } // with Extended Distance tens of thousands of chunks are written in a few minutes: to wait for the disk after each write held that up until the memory was full. Closing the world still flushes the files; Java writes this way on Linux and macOS
	@Override public int getPort() { return this.publishedPort; }
	@Override public boolean isPublished() { return this.multiplayerScope != MultiplayerScope.OFF; }

	@Override
	public SystemReport fillServerSystemReport(SystemReport report) {
		report.setDetail("Type", "Integrated Server"); report.setDetail("Is Modded", () -> this.getModdedStatus().fullDescription()); return report;
	}

	@Override
	public boolean publishServer(MultiplayerScope scope, boolean allowCommands, int port) {
		this.setGuestCommandAccess(allowCommands);
		return this.publishServer(scope, port);
	}

	boolean publishServer(MultiplayerScope scope, int port) {
		if (scope == MultiplayerScope.OFF || this.isPublished()) return false;
		try {
			this.getConnection().startTcpServerListener(null, port);
			LOGGER.info("Published LAN server on port {}", port);
			this.publishedPort = port;
			this.lanPinger = new LanServerPinger(this.getMotd(), Integer.toString(port));
			this.lanPinger.start();
			this.multiplayerScope = scope;
			return true;
		} catch (Exception e) { return false; } // IOException; netty throws its BindException unchecked
	}

	@Override
	public boolean unpublishServer() {
		if (!this.isPublished()) return false;
		LOGGER.info("Unpublishing integrated server (was on port {})", this.publishedPort);
		this.getConnection().stopTcpServerListener(); // closes the owner's listener as well (not the connections): it is opened again below
		Component reason = Component.translatable("multiplayer.disconnect.server_shutdown");
		for (ServerPlayer player : List.copyOf(this.getPlayerList().getPlayers())) if (!player.getUUID().equals(this.uuid)) player.connection.disconnect(reason);
		this.teardownPublishedState();
		try { this.listenForOwner(); } catch (Exception e) { LOGGER.warn("The owner's port cannot be opened again: {}", e.toString()); }
		return true;
	}

	void setWorldGameType(GameType mode) { this.setDefaultGameType(mode); this.updateGameModeBasedOnPermission(); }

	void setPersonalGameType(GameType mode) { ServerPlayer owner = this.uuid == null ? null : this.getPlayerList().getPlayer(this.uuid); if (owner != null) owner.setGameMode(mode); }

	@Override
	public int enforceGameTypeForPlayers(@Nullable GameType mode) { return mode == null ? 0 : this.updateGameModeBasedOnPermission(); }

	void setWorldAllowCommands(boolean allow) { this.getWorldData().setAllowCommands(allow); this.updateGameModeBasedOnPermission(); this.updatePermissions(); }

	private int updateGameModeBasedOnPermission() {
		if (!this.forceGameMode()) return 0;
		int count = 0;
		for (ServerPlayer player : this.getPlayerList().getPlayers()) if (!player.permissions().hasPermission(Permissions.COMMANDS_GAMEMASTER) && player.setGameMode(this.getWorldData().getGameType())) count++;
		return count;
	}

	@Override
	public LevelBasedPermissionSet getProfilePermissions(NameAndId who) {
		if (this.isSingleplayerOwner(who)) {
			if (this.getPlayerList().isOp(who)) return LevelBasedPermissionSet.OWNER;
		} else if (this.worldData.isAllowCommands()) {
			return this.guestCommandAccess ? LevelBasedPermissionSet.GAMEMASTER : LevelBasedPermissionSet.ALL; // getCustomPermissionLevel
		}
		return super.getProfilePermissions(who);
	}

	void setGuestCommandAccess(boolean access) { this.guestCommandAccess = access; this.updatePermissions(); this.updateGameModeBasedOnPermission(); }

	private void updatePermissions() { for (ServerPlayer player : this.getPlayerList().getPlayers()) this.getPlayerList().sendPlayerPermissionLevel(player); }

	private void teardownPublishedState() { this.stopLanPinger(); this.publishedPort = -1; this.multiplayerScope = MultiplayerScope.OFF; }

	private void stopLanPinger() { if (this.lanPinger != null) { this.lanPinger.interrupt(); this.lanPinger = null; } }

	@Override
	protected void stopServer() { this.teardownPublishedState(); super.stopServer(); }

	@Override
	public void halt(boolean wait) {
		if (this.isRunning() && !this.isStopped()) this.executeBlocking(() -> { for (ServerPlayer player : List.copyOf(this.getPlayerList().getPlayers())) if (!player.getUUID().equals(this.uuid)) this.getPlayerList().remove(player); });
		super.halt(wait);
		this.stopLanPinger();
	}

	@Override
	protected void onServerExit() { // the program ends with its server
		this.link.close();
		Util.shutdownExecutors();
		LOGGER.info("The world is saved");
		org.apache.logging.log4j.LogManager.shutdown();
		Runtime.getRuntime().halt(0);
	}

	@Override
	public boolean isSingleplayerOwner(NameAndId who) { return this.getSingleplayerProfile() != null && who.name().equalsIgnoreCase(this.getSingleplayerProfile().name()); }

	@Override
	public @Nullable GameType getForcedGameType() { return this.forceGameMode() && this.isPublished() && !this.isHardcore() ? this.worldData.getGameType() : null; }

	@Override public boolean forceGameMode() { return this.forceGameMode; }
	@Override public void setForceGameMode(boolean force) { this.forceGameMode = force; this.enforceGameTypeForPlayers(this.getDefaultGameType()); }

	@Override
	protected GlobalPos selectLevelLoadFocusPos() {
		UUID last = this.worldData.getSinglePlayerUUID();
		Optional<CompoundTag> data = last == null ? Optional.empty() : this.playerDataStorage.load(new NameAndId(last, "<single player owner>"));
		if (data.isPresent()) try (ProblemReporter.ScopedCollector reporter = new ProblemReporter.ScopedCollector(LOGGER)) {
			ServerPlayer.SavedPosition saved = TagValueInput.create(reporter, this.registryAccess(), data.get()).read(ServerPlayer.SavedPosition.MAP_CODEC).orElse(ServerPlayer.SavedPosition.EMPTY);
			if (saved.dimension().isPresent() && saved.position().isPresent()) return new GlobalPos(saved.dimension().get(), BlockPos.containing(saved.position().get()));
		}
		return super.selectLevelLoadFocusPos();
	}

	@Override
	public void sendLowDiskSpaceWarning() { // minecraft.sendLowDiskSpaceWarning(): the packet does the same in the client
		super.sendLowDiskSpaceWarning();
		ServerPlayer owner = this.uuid == null || this.getPlayerList() == null ? null : this.getPlayerList().getPlayer(this.uuid); if (owner != null) owner.connection.send(ClientboundLowDiskSpaceWarningPacket.INSTANCE);
	}

	@Override
	public void reportChunkLoadFailure(Throwable t, RegionStorageInfo info, ChunkPos pos) { super.reportChunkLoadFailure(t, info, pos); this.warnOnLowDiskSpace(); this.link.push("@chunkload " + pos.x() + " " + pos.z()); } // SystemToast.onChunkLoadFailure

	@Override
	public void reportChunkSaveFailure(Throwable t, RegionStorageInfo info, ChunkPos pos) { super.reportChunkSaveFailure(t, info, pos); this.warnOnLowDiskSpace(); this.link.push("@chunksave " + pos.x() + " " + pos.z()); }

	// ------------------------------------------------------------------ start (WorldOpenFlows, CreateWorldScreen.createNewWorld, Minecraft.doWorldLoad)

	public static void main(String[] args) {
		List<String> options = List.of(args);
		try {
			SharedConstants.tryDetectVersion(); CrashReport.preload();
			Settings settings = new Settings(Path.of("server.properties"));
			ConsoleLink link = new ConsoleLink(settings.vanilla.rconPort, settings.vanilla.rconPassword); // first, so that a second server on the same port ends here
			Bootstrap.bootStrap(); Bootstrap.validate(); Util.startTimerHackThread(); HeapKeeper.start();
			Path worlds = Path.of("").toAbsolutePath(); String folder = settings.vanilla.levelName;
			if (Path.of(folder).getNameCount() != 1 || folder.equals("..") || folder.equals(".")) throw new IllegalArgumentException("not a world folder: " + folder);
			PaperWorld.Result converted = PaperWorld.convertIfNeeded(worlds, folder, settings.profile().id()); // throws when it fails, the world is as it was then
			if (converted != null) System.out.println("MCOWN CONVERTED\t" + converted.backup() + "\t" + converted.backupSize()); // the client shows the backup message for it

			LevelStorageSource source = new LevelStorageSource(worlds, worlds.resolve("backups"), LevelStorageSource.parseValidator(worlds.resolve("allowed_symlinks.txt")), DataFixers.getDataFixer());
			LevelStorageSource.LevelStorageAccess access = source.validateAndCreateAccess(folder);
			Dynamic<?> tag = null;
			if (access.hasWorldData()) {
				Dynamic<?> unfixed = access.getUnfixedDataTagWithFallback(); LevelSummary summary = access.fixAndGetSummaryFromTag(unfixed);
				if (summary.requiresManualConversion() || !summary.isCompatible()) throw new IllegalStateException("This world was created by an incompatible version.");
				tag = DataFixers.getFileFixer().fix(access, unfixed, new UpgradeProgress());
			}
			boolean safeMode = options.contains("--safeMode"), bonusChest = options.contains("--bonusChest");
			PackRepository packs = ServerPacksSource.createPackRepository(access);
			WorldStem stem = loadStem(access, packs, tag, safeMode, bonusChest, settings);
			access.saveDataTag(stem.worldDataAndGenSettings().data());
			Optional<GameRules> rules = gameRules(settings.raw.getProperty("mcunreal-gamerules", ""), stem.worldDataAndGenSettings().data().enabledFeatures());
			Services services = OwnServices.create(settings, worlds.toFile());
			OwnServer server = MinecraftServer.spin(thread -> new OwnServer(thread, access, packs, stem, rules, settings, services, link));
			Thread hook = new Thread(() -> server.halt(true), "Server Shutdown Thread"); hook.setUncaughtExceptionHandler(new DefaultUncaughtExceptionHandler(LOGGER)); Runtime.getRuntime().addShutdownHook(hook);
			readInput(server, settings.stopWithInput);
		} catch (PaperWorld.Failed e) {
			LOGGER.error("The world could not be converted and was left as it is", e); System.out.println("MCOWN CONVERTFAILED\t" + String.valueOf(e.getMessage()).replaceAll("[\\t\\r\\n]", " ")); end(3);
		} catch (Throwable t) { LOGGER.error(LogUtils.FATAL_MARKER, "Failed to start the minecraft server", t); end(1); }
	}

	private static void end(int code) { System.out.flush(); org.apache.logging.log4j.LogManager.shutdown(); Runtime.getRuntime().halt(code); }

	private static void readInput(OwnServer server, boolean stopAtEnd) {
		Thread reader = new Thread(() -> {
			try (BufferedReader in = new BufferedReader(new InputStreamReader(System.in, StandardCharsets.UTF_8))) {
				for (String line; (line = in.readLine()) != null;) if (!line.isBlank()) { String answer = server.command(line); if (!answer.isEmpty()) LOGGER.info("{}", answer); }
			} catch (IOException e) { LOGGER.warn("Console input ended: {}", e.toString()); }
			if (stopAtEnd && server.isRunning()) { LOGGER.info("The game is gone, saving and stopping"); server.halt(false); } // Java's server lives inside the game's program and ends with it; here the pipe closes
		}, "Server console handler");
		reader.setDaemon(true); reader.setUncaughtExceptionHandler(new DefaultUncaughtExceptionHandler(LOGGER)); reader.start();
	}

	private static WorldStem loadStem(LevelStorageSource.LevelStorageAccess access, PackRepository packs, @Nullable Dynamic<?> tag, boolean safeMode, boolean bonusChest, Settings settings) throws Exception {
		WorldLoader.PackConfig packConfig = tag != null ? LevelStorageSource.getPackConfig(tag, packs, safeMode)
			: new WorldLoader.PackConfig(packs, new WorldDataConfiguration(settings.vanilla.initialDataPackConfiguration, FeatureFlags.DEFAULT_FLAGS), safeMode, true); // as Main.loadOrCreateConfig: the features follow from the chosen packs
		WorldLoader.InitConfig config = new WorldLoader.InitConfig(packConfig, Commands.CommandSelection.INTEGRATED, LevelBasedPermissionSet.GAMEMASTER);
		return Util.<WorldStem>blockUntilDone(executor -> WorldLoader.load(config, context -> {
			Registry<LevelStem> dimensions = context.datapackDimensions().lookupOrThrow(Registries.LEVEL_STEM);
			if (tag != null) {
				LevelDataAndDimensions data = LevelStorageSource.getLevelDataAndDimensions(access, tag, context.dataConfiguration(), dimensions, context.datapackWorldRegistries());
				return new WorldLoader.DataLoadOutput<>(data.worldDataAndGenSettings(), data.dimensions().dimensionsRegistryAccess());
			}
			LOGGER.info("No existing world data, creating new world");
			DedicatedServerProperties p = settings.vanilla;
			LevelSettings level = new LevelSettings(settings.name.isEmpty() ? p.levelName : settings.name, p.gameMode.get(), new LevelSettings.DifficultySettings(p.difficulty.get(), p.hardcore, false), Boolean.TRUE.equals(settings.allowCommands), context.dataConfiguration()); // CreateWorldScreen.createLevelSettings
			WorldDimensions chosen = p.createDimensions(context.datapackWorldRegistries()); WorldDimensions.Complete done = chosen.bake(dimensions);
			PrimaryLevelData data = new PrimaryLevelData(level, done.specialWorldProperty(), done.lifecycle().add(context.datapackWorldRegistries().allRegistriesLifecycle()));
			return new WorldLoader.DataLoadOutput<>(new LevelDataAndDimensions.WorldDataAndGenSettings(data, new WorldGenSettings(p.worldOptions.withBonusChest(bonusChest), chosen)), done.dimensionsRegistryAccess());
		}, WorldStem::new, Util.backgroundExecutor(), executor)).get();
	}

	/** The rules of the create page, "name=value,name=value" (uiState.getGameRules); empty for a world that has its own. */
	private static Optional<GameRules> gameRules(String text, net.minecraft.world.flag.FeatureFlagSet features) {
		if (text.isBlank()) return Optional.empty();
		GameRules rules = new GameRules(features);
		for (String part : text.split(",")) {
			int at = part.indexOf('='); Identifier id = at > 0 ? Identifier.tryParse(part.substring(0, at).trim()) : null; GameRule<?> rule = id == null ? null : BuiltInRegistries.GAME_RULE.getValue(id);
			if (rule == null) LOGGER.warn("Unknown game rule in '{}'", part); else setRule(rules, rule, part.substring(at + 1).trim());
		}
		return Optional.of(rules);
	}

	private static <T> void setRule(GameRules rules, GameRule<T> rule, String value) { rule.deserialize(value).ifSuccess(v -> rules.set(rule, v, null)).ifError(e -> LOGGER.warn("Game rule {}: {}", rule.id(), e.message())); }
}
