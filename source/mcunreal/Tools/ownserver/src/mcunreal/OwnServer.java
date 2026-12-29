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
	volatile boolean clientPaused = false; // the client shows a page that stops the time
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

	/** Who is in the world; the owner is remembered. */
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
			if (owner) { this.server.uuid = player.getUUID(); this.server.f3.attach(connection, player.getUUID()); }
			super.placeNewPlayer(connection, player, cookie);
		}
	}

	@Override
	protected boolean initServer() throws IOException {
		long began = System.nanoTime(); WorldData world = this.getWorldData(); LOGGER.info("The server of the own world starts, for {}", SharedConstants.getCurrentVersion().name()); this.setUsesAuthentication(this.settings.online); // for guests; the owner is let in by name before that is asked
		if (this.settings.allowCommands != null) world.setAllowCommands(this.settings.allowCommands); this.loadLevel(); this.setMotd(this.getSingleplayerProfile() == null ? world.getLevelName() : this.getSingleplayerProfile().name() + " - " + world.getLevelName()); this.saveEverything(false, true, true); this.setPort(this.settings.vanilla.serverPort);
		try { this.listenForOwner(); } catch (Exception e) { LOGGER.warn("The port {} is taken: {}", this.settings.vanilla.serverPort, e.toString()); return false; }
		this.link.ready(this); LOGGER.info("Done ({}s)! For help, type \"help\"", (System.nanoTime() - began) / 1_000_000 / 1000.0); return true; // the client waits for this line
	}

	private void listenForOwner() throws IOException { this.getConnection().startTcpServerListener(InetAddress.getByName("127.0.0.1"), this.settings.vanilla.serverPort); }

	@Override
	public boolean isPaused() { return this.paused; }

	@Override
	protected void tickServer(BooleanSupplier haveTime) {
		this.tickBegan = System.nanoTime(); PlayerList all = this.getPlayerList(); boolean rests = all.getPlayers().isEmpty() || this.clientPaused && !this.isPublished(), changes = rests != this.paused; this.paused = rests; // with guests nobody can stop the time
		if (rests) { if (changes) { LOGGER.info("The world rests and is saved"); this.saveEverything(false, false, false); } this.tickConnection(); all.getPlayers().forEach(p -> p.awardStat(Stats.TOTAL_WORLD_TIME)); }
		else { if (changes) this.forceGameTimeSynchronization(); super.tickServer(this.putsAway(haveTime)); this.followDistances(all); }
		this.f3.tick(); this.far.tick(this.uuid, this.tickBegan); this.pushState();
	}

	/** Chunks are put away only in the first 20 ms of a tick, or for 3 ms when the game itself took longer: with 128 chunks there is always something to put away. */
	private BooleanSupplier putsAway(BooleanSupplier haveTime) {
		long early = this.tickBegan + 20_000_000L; long[] until = {0L};
		return () -> { long now = System.nanoTime(); if (now < early) return haveTime.getAsBoolean(); if (until[0] == 0L) until[0] = now + 3_000_000L; return now < until[0]; };
	}

	/** The distances of the client's options, when they have changed. */
	private void followDistances(PlayerList all) {
		int seen = Math.max(2, this.settings.viewDistance), alive = Math.max(2, this.settings.simulationDistance); if (seen == all.getViewDistance() && alive == this.previousSimulationDistance) return;
		LOGGER.info("Distances: {} chunks to see, {} chunks alive", seen, alive); if (seen != all.getViewDistance()) all.setViewDistance(seen); if (alive != this.previousSimulationDistance) all.setSimulationDistance(this.previousSimulationDistance = alive);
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

	// ------------------------------------------------------------------ what the server asks about itself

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
		if (this.isPublished() || scope == MultiplayerScope.OFF) return false;
		try { this.getConnection().startTcpServerListener(null, port); this.lanPinger = new LanServerPinger(this.getMotd(), String.valueOf(port)); } catch (Exception e) { LOGGER.warn("Guests can not come in by port {}: {}", port, e.toString()); return false; }
		this.multiplayerScope = scope; this.publishedPort = port; this.lanPinger.start(); LOGGER.info("Open for guests on port {}", port); return true;
	}

	@Override
	public boolean unpublishServer() {
		if (!this.isPublished()) return false; LOGGER.info("No longer open for guests"); this.getConnection().stopTcpServerListener(); // that shuts the owner's door as well, it is opened again below
		for (ServerPlayer guest : List.copyOf(this.getPlayerList().getPlayers())) if (!guest.getUUID().equals(this.uuid)) guest.connection.disconnect(Component.translatable("multiplayer.disconnect.server_shutdown"));
		this.closeForGuests(); try { this.listenForOwner(); } catch (Exception e) { LOGGER.warn("The owner's port cannot be opened again: {}", e.toString()); } return true;
	}

	void setWorldGameType(GameType mode) { this.setDefaultGameType(mode); this.updateGameModeBasedOnPermission(); }

	void setPersonalGameType(GameType mode) { ServerPlayer owner = this.uuid == null ? null : this.getPlayerList().getPlayer(this.uuid); if (owner != null) owner.setGameMode(mode); }

	@Override
	public int enforceGameTypeForPlayers(@Nullable GameType mode) { return mode == null ? 0 : this.updateGameModeBasedOnPermission(); }

	void setWorldAllowCommands(boolean allow) { this.getWorldData().setAllowCommands(allow); this.updateGameModeBasedOnPermission(); this.updatePermissions(); }

	private int updateGameModeBasedOnPermission() {
		int changed = 0; GameType mode = this.getWorldData().getGameType(); if (this.forceGameMode()) for (ServerPlayer p : this.getPlayerList().getPlayers()) if (!p.permissions().hasPermission(Permissions.COMMANDS_GAMEMASTER) && p.setGameMode(mode)) ++changed; return changed;
	}

	@Override
	public LevelBasedPermissionSet getProfilePermissions(NameAndId who) {
		boolean owner = this.isSingleplayerOwner(who); if (owner ? !this.getPlayerList().isOp(who) : !this.worldData.isAllowCommands()) return super.getProfilePermissions(who);
		return owner ? LevelBasedPermissionSet.OWNER : this.guestCommandAccess ? LevelBasedPermissionSet.GAMEMASTER : LevelBasedPermissionSet.ALL;
	}

	void setGuestCommandAccess(boolean access) { this.guestCommandAccess = access; this.updatePermissions(); this.updateGameModeBasedOnPermission(); }

	private void updatePermissions() { for (ServerPlayer player : this.getPlayerList().getPlayers()) this.getPlayerList().sendPlayerPermissionLevel(player); }

	private void closeForGuests() { LanServerPinger calls = this.lanPinger; this.lanPinger = null; this.publishedPort = -1; this.multiplayerScope = MultiplayerScope.OFF; if (calls != null) calls.interrupt(); }

	@Override
	protected void stopServer() { this.closeForGuests(); super.stopServer(); }

	@Override
	public void halt(boolean wait) {
		if (this.isRunning() && !this.isStopped()) this.executeBlocking(() -> { for (ServerPlayer player : List.copyOf(this.getPlayerList().getPlayers())) if (!player.getUUID().equals(this.uuid)) this.getPlayerList().remove(player); });
		super.halt(wait);
		this.closeForGuests();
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
