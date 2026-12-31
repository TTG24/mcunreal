package mcunreal;

import com.mojang.authlib.GameProfile;
import com.mojang.logging.LogUtils;
import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.function.*;
import net.minecraft.SystemReport;
import net.minecraft.core.*;
import net.minecraft.network.Connection;
import net.minecraft.network.chat.Component;
import net.minecraft.network.protocol.game.ClientboundLowDiskSpaceWarningPacket;
import net.minecraft.server.*;
import net.minecraft.server.level.ServerPlayer;
import net.minecraft.server.level.progress.LoggingLevelLoadListener;
import net.minecraft.server.network.CommonListenerCookie;
import net.minecraft.server.notifications.NotificationManager;
import net.minecraft.server.packs.repository.PackRepository;
import net.minecraft.server.permissions.*;
import net.minecraft.server.players.*;
import net.minecraft.server.rcon.RconConsoleSource;
import net.minecraft.stats.Stats;
import net.minecraft.util.*;
import net.minecraft.util.datafix.DataFixers;
import net.minecraft.util.debugchart.SampleLogger;
import net.minecraft.world.level.*;
import net.minecraft.world.level.chunk.storage.RegionStorageInfo;
import net.minecraft.world.level.gamerules.GameRules;
import net.minecraft.world.level.storage.*;
import org.jspecify.annotations.Nullable;
import org.slf4j.Logger;

/**
 * The world of a single player: the server code of the player's own Minecraft, with one owner who may pause it, open it for the local network and change its rules.
 * The game talks to it over a line of its own (ConsoleLink); OwnStart opens the world.
 */
public class OwnServer extends net.minecraft.server.dedicated.DedicatedServer { // many mods ask for that class, and then do what they do on every server; what only a public server needs is switched off below
	static final Logger LOGGER = LogUtils.getLogger();
	private static final int GUESTS = 7; private static final long GOOD_TICK = 20_000_000L, LITTLE_MORE = 3_000_000L; // nanoseconds

	final OwnSettings settings; private final ConsoleLink link; private final RconConsoleSource console = new RconConsoleSource(this); private final F3Values f3 = new F3Values(this); private final FarChunks far = new FarChunks(this);
	private volatile boolean wantsPause, rests = true, saves, guestsCommand, oneMode = true; // rests: time stands still; oneMode: everybody plays in the mode of the world
	private @Nullable UUID owner; private int shownSimulation; private volatile @Nullable Open open; // Open: the door to the local network

	private record Open(MultiplayerScope scope, int port, LanCall call) { }

	OwnServer(Thread thread, LevelStorageSource.LevelStorageAccess access, PackRepository packs, WorldStem stem, Optional<GameRules> rules, OwnSettings settings, Services services, ConsoleLink link) {
		super(thread, access, packs, stem, rules, new net.minecraft.server.dedicated.DedicatedServerSettings(settings.file), DataFixers.getDataFixer(), services, null, new NotificationManager());
		this.settings = settings; this.link = link; this.setSingleplayerProfile(settings.profile()); this.setPlayerList(new Players(this));
	}

	private static final class Players extends net.minecraft.server.dedicated.DedicatedPlayerList {
		private final OwnServer world; Players(OwnServer world) { super(world, world.registries(), world.playerDataStorage); this.world = world; this.getOps().clear(); this.getWhiteList().clear(); this.getBans().clear(); this.getIpBans().clear(); /* these belong to one evening, not to all worlds */ this.setViewDistance(Math.max(world.settings.view, 2)); }
		@Override public Component canPlayerLogin(SocketAddress from, NameAndId who) { boolean twice = this.world.isSingleplayerOwner(who) && this.getPlayerByName(who.name()) != null; return twice ? Component.translatable("multiplayer.disconnect.name_taken") : super.canPlayerLogin(from, who); }
		@Override public void placeNewPlayer(Connection line, ServerPlayer player, CommonListenerCookie cookie) { if (this.world.isSingleplayerOwner(player.nameAndId())) { this.world.owner = player.getUUID(); this.world.f3.attach(line, player.getUUID()); } super.placeNewPlayer(line, player, cookie); }
	}

	private @Nullable ServerPlayer owner() { return this.owner == null || this.getPlayerList() == null ? null : this.getPlayerList().getPlayer(this.owner); }
	private List<ServerPlayer> guests() { return this.getPlayerList().getPlayers().stream().filter(p -> !p.getUUID().equals(this.owner)).toList(); }
	private boolean mayCommand(ServerPlayer p) { return p.permissions().hasPermission(Permissions.COMMANDS_GAMEMASTER); }

	// ------------------------------------------------------------------ its life

	@Override protected boolean initServer() throws IOException {
		long began = System.nanoTime(); WorldData data = this.getWorldData(); this.setUsesAuthentication(this.settings.online); if (this.settings.commands != null) data.setAllowCommands(this.settings.commands);
		if (!ServerDoorHooks.start(this, "handleServerAboutToStart")) return false; this.loadLevel(); if (this.link == null) { this.learned(); return false; } this.setMotd(this.settings.profile().name() + " - " + data.getLevelName()); this.saveEverything(false, true, true); this.setPort(this.settings.world.serverPort); // saved once before anybody plays in it
		try { this.openForOwner(); } catch (Exception e) { LOGGER.warn("The port {} of this computer is taken: {}", this.settings.world.serverPort, e.toString()); return false; }
		if (!ServerDoorHooks.start(this, "handleServerStarting")) return false; this.link.ready(this); LOGGER.info("Done ({})! The world is open", String.format(Locale.ROOT, "%.3fs", (System.nanoTime() - began) / 1e9)); return true; // the game waits for "Done ("
	}

	void learned() { } // a world that is only opened to look at the mods has no line to the game

	private void openForOwner() throws IOException { this.getConnection().startTcpServerListener(InetAddress.getByName("127.0.0.1"), this.settings.world.serverPort); }

	@Override protected void tickServer(BooleanSupplier hasTime) {
		long began = System.nanoTime(); boolean did = this.rests; this.rests = this.getPlayerList().getPlayers().isEmpty() || this.wantsPause && this.open == null; // with guests in it a world does not stop
		if (this.rests) { if (!did) { LOGGER.info("The world rests and is saved"); this.saveEverything(false, false, false); } this.tickConnection(); for (ServerPlayer p : this.getPlayerList().getPlayers()) p.awardStat(Stats.TOTAL_WORLD_TIME); }
		else {
			if (did) this.forceGameTimeSynchronization();
			super.tickServer(new BooleanSupplier() { // chunks may be put away in the first part of a tick, and always for a moment: with a far view there is no end to it
				private long until; @Override public boolean getAsBoolean() { long now = System.nanoTime(); if (now - began < GOOD_TICK) return hasTime.getAsBoolean(); if (this.until == 0) this.until = now + LITTLE_MORE; return now < this.until; }
			});
			int view = Math.max(this.settings.view, 2), simulation = Math.max(this.settings.simulation, 2); if (view != this.getPlayerList().getViewDistance() || simulation != this.shownSimulation) { this.getPlayerList().setViewDistance(view); this.getPlayerList().setSimulationDistance(this.shownSimulation = simulation); LOGGER.info("Distances: {} chunks to see, {} chunks alive", view, simulation); }
		}
		this.f3.tick(); this.far.tick(this.owner, began); this.tellState();
	}

	@Override public boolean isPaused() { return this.rests; }
	@Override public boolean saveEverything(boolean quiet, boolean flush, boolean force) { this.saves = true; this.tellState(); this.far.hide(); try { return super.saveEverything(quiet, flush, force); } finally { this.far.show(); this.saves = false; this.tellState(); } } // the far chunks are not saved: nobody has been there
	@Override protected void stopServer() { this.shut(); super.stopServer(); }
	@Override public void halt(boolean wait) { if (this.isRunning() && !this.isStopped()) this.executeBlocking(() -> this.guests().forEach(this.getPlayerList()::remove)); super.halt(wait); }
	@Override protected void onServerExit() { if (this.link != null) this.link.close(); Util.shutdownExecutors(); LOGGER.info("The world is saved"); OwnStart.end(0); } // the program ends with its world

	// ------------------------------------------------------------------ guests from the local network

	@Override public boolean isPublished() { return this.open != null; }
	@Override public int getPort() { Open o = this.open; return o == null ? -1 : o.port; }
	@Override public boolean publishServer(MultiplayerScope scope, boolean commands, int port) { this.letGuestsCommand(commands); return this.openTo(scope, port); }
	private boolean openTo(MultiplayerScope scope, int port) {
		if (this.open != null || scope == MultiplayerScope.OFF) return false;
		try { this.getConnection().startTcpServerListener(null, port); this.open = new Open(scope, port, new LanCall(this.getMotd(), port)); LOGGER.info("Open for the local network on port {}", port); return true; } catch (Exception e) { LOGGER.warn("Port {} cannot be opened: {}", port, e.toString()); return false; }
	}
	private void shut() { Open o = this.open; this.open = null; if (o != null) o.call.close(); }
	@Override public boolean unpublishServer() {
		if (this.open == null) return false; this.getConnection().stopTcpServerListener(); Component why = Component.translatable("multiplayer.disconnect.server_shutdown"); this.guests().forEach(p -> p.connection.disconnect(why)); this.shut();
		try { this.openForOwner(); } catch (Exception e) { LOGGER.warn("The owner's port cannot be opened again: {}", e.toString()); } return true; // closing the door has closed it too
	}

	// ------------------------------------------------------------------ who may do what

	@Override public boolean isSingleplayerOwner(NameAndId who) { return this.settings.owner.equalsIgnoreCase(who.name()); }
	@Override public LevelBasedPermissionSet getProfilePermissions(NameAndId who) {
		if (this.isSingleplayerOwner(who)) return this.getPlayerList().isOp(who) ? LevelBasedPermissionSet.OWNER : super.getProfilePermissions(who);
		return !this.getWorldData().isAllowCommands() ? super.getProfilePermissions(who) : this.guestsCommand ? LevelBasedPermissionSet.GAMEMASTER : LevelBasedPermissionSet.ALL;
	}
	@Override public boolean isUsingWhitelist() { return false; } // who is let in decides the owner by opening the world
	@Override public boolean isEnforceWhitelist() { return false; }
	private void letGuestsCommand(boolean may) { this.guestsCommand = may; this.sayRights(); }
	private void sayRights() { for (ServerPlayer p : this.getPlayerList().getPlayers()) this.getPlayerList().sendPlayerPermissionLevel(p); this.sameMode(); }
	private int sameMode() { if (!this.oneMode) return 0; GameType mode = this.getWorldData().getGameType(); return (int) this.getPlayerList().getPlayers().stream().filter(p -> !this.mayCommand(p) && p.setGameMode(mode)).count(); }
	@Override public int enforceGameTypeForPlayers(@Nullable GameType mode) { return mode == null ? 0 : this.sameMode(); }
	@Override public boolean forceGameMode() { return this.oneMode; }
	@Override public void setForceGameMode(boolean one) { this.oneMode = one; this.sameMode(); }
	@Override public @Nullable GameType getForcedGameType() { return this.open != null && this.oneMode && !this.isHardcore() ? this.getWorldData().getGameType() : null; }

	// ------------------------------------------------------------------ what Minecraft asks its server

	@Override public boolean isDedicatedServer() { return !ServerDoorHooks.LOADER.isEmpty(); } // the loader runs as for a server, so its mods may only do what they do there
	private String motd = ""; @Override public String getMotd() { return this.motd; } @Override public void setMotd(String text) { this.motd = text; }
	@Override protected void forceDifficulty() { } @Override public GameType gameMode() { return this.getWorldData().getGameType(); }
	@Override public boolean allowFlight() { return true; } @Override public boolean isUnderSpawnProtection(net.minecraft.server.level.ServerLevel level, net.minecraft.core.BlockPos at, net.minecraft.world.entity.player.Player who) { return false; } @Override public boolean enforceSecureProfile() { return false; }
	@Override public int pauseWhenEmptySeconds() { return 0; } @Override public int playerIdleTimeout() { return 0; } @Override public boolean repliesToStatus() { return true; }
	@Override public boolean shouldInformAdmins() { return true; }
	@Override public boolean shouldRconBroadcast() { return false; } // what the game says over its line does not belong into the chat
	@Override public boolean useNativeTransport() { return true; }
	@Override public boolean isTickTimeLoggingEnabled() { return true; }
	@Override protected SampleLogger getTickTimeLogger() { return this.f3.tickTimes; }
	@Override public int getMaxPlayers() { return GUESTS + 1; }
	@Override public int getRateLimitPacketsPerSecond() { return 0; }
	@Override public int getCommandSpamThresholdSeconds() { return 0; }
	@Override public int getChatSpamThresholdSeconds() { return 0; }
	@Override public LevelBasedPermissionSet operatorUserPermissions() { return LevelBasedPermissionSet.GAMEMASTER; }
	@Override public LevelBasedPermissionSet getFunctionCompilationPermissions() { return LevelBasedPermissionSet.GAMEMASTER; }
	@Override public int getScaledTrackingDistance(int blocks) { return (int) (blocks * this.settings.creatures); }
	@Override public boolean forceSynchronousWrites() { return this.settings.waitForDisk && !Boolean.getBoolean("mcunreal.far"); } // a far view writes tens of thousands of chunks in minutes: waiting for the disk each time filled the memory. Leaving the world still waits for all of it
	@Override public SystemReport fillServerSystemReport(SystemReport r) { r.setDetail("Type", "World of a single player (MCUnreal)"); r.setDetail("Is Modded", () -> this.getModdedStatus().fullDescription()); return r; }
	@Override protected GlobalPos selectLevelLoadFocusPos() { // where the owner was last: the chunks there are loaded before he comes
		UUID who = this.getWorldData().getSinglePlayerUUID(); LastPlace.Place p = who == null ? null : LastPlace.place(this.playerDataStorage.load(new NameAndId(who, this.settings.owner)), this.registryAccess()); return p == null ? super.selectLevelLoadFocusPos() : new GlobalPos(p.world(), p.at());
	}
	@Override public void sendLowDiskSpaceWarning() { super.sendLowDiskSpaceWarning(); ServerPlayer p = this.owner(); if (p != null) p.connection.send(ClientboundLowDiskSpaceWarningPacket.INSTANCE); }
	@Override public void reportChunkLoadFailure(Throwable t, RegionStorageInfo info, ChunkPos at) { super.reportChunkLoadFailure(t, info, at); this.brokenChunk("@chunkload", at); }
	@Override public void reportChunkSaveFailure(Throwable t, RegionStorageInfo info, ChunkPos at) { super.reportChunkSaveFailure(t, info, at); this.brokenChunk("@chunksave", at); }
	private void brokenChunk(String what, ChunkPos at) { this.warnOnLowDiskSpace(); this.link.push(what + " " + at.x() + " " + at.z()); }

	// ------------------------------------------------------------------ the line to the game (Net/MCOwnServer.cpp)

	private static String bit(boolean b) { return b ? "1" : "0"; }
	String state() {
		WorldData w = this.getWorldData(); Map<String, Object> all = new LinkedHashMap<>(); all.put("paused", bit(this.rests)); all.put("saving", bit(this.saves)); all.put("lan", bit(this.isPublished())); all.put("port", this.getPort()); all.put("commands", bit(w.isAllowCommands())); all.put("guests", bit(this.guestsCommand)); all.put("force", bit(this.oneMode)); all.put("mode", this.getDefaultGameType().getId());
		all.put("difficulty", w.getDifficulty().getId()); all.put("locked", bit(w.overworldData().isDifficultyLocked())); all.put("hardcore", bit(this.isHardcore())); all.put("view", this.settings.view); all.put("sim", this.settings.simulation); all.put("far", this.far.wanted()); all.put("motd", URLEncoder.encode(String.valueOf(this.getMotd()), StandardCharsets.UTF_8));
		StringBuilder s = new StringBuilder("@state"); all.forEach((k, v) -> s.append(' ').append(k).append('=').append(v)); return s.toString();
	}
	private void tellState() { if (this.link != null && (this.saves || this.isReady())) this.link.push(this.state()); }

	private String did(Runnable what) { this.executeBlocking(what); this.tellState(); return "ok"; }
	private String far(String[] w) { if (w.length > 1) switch (w[1]) { case "again" -> this.far.again(); case "need" -> this.far.need(w); default -> this.far.want(Integer.parseInt(w[1])); } return this.far.state(); }
	private String say(String text) { String[] answer = { "" }; this.executeBlocking(() -> { this.console.prepareForCommand(); this.getCommands().performPrefixedCommand(this.console.createCommandSourceStack(), text); answer[0] = this.console.getCommandResponse(); }); return answer[0]; }

	private boolean asked(BooleanSupplier what) { boolean[] ok = new boolean[1]; this.did(() -> ok[0] = what.getAsBoolean()); return ok[0]; }
	private String own(String[] w) { // what the game may ask for; null: it is a command of Minecraft
		boolean on = w.length > 1 && w[1].equals("1"); return switch (w[0]) {
			case "@pause" -> { this.wantsPause = on; yield "ok"; } case "@state" -> this.state(); case "@far" -> this.far(w);
			case "@options" -> { OwnSettings s = this.settings; s.view = Integer.parseInt(w[1]); s.simulation = Integer.parseInt(w[2]); s.creatures = Double.parseDouble(w[3]); s.waitForDisk = w[4].equals("1"); yield "ok"; }
			case "@commands" -> this.did(() -> { this.getWorldData().setAllowCommands(on); this.sayRights(); }); case "@guests" -> this.did(() -> this.letGuestsCommand(on)); case "@force" -> this.did(() -> this.setForceGameMode(on));
			case "@mode" -> this.did(() -> { this.setDefaultGameType(GameType.byId(Integer.parseInt(w[1]))); this.sameMode(); }); case "@ownmode" -> this.did(() -> { ServerPlayer p = this.owner(); if (p != null) p.setGameMode(GameType.byId(Integer.parseInt(w[1]))); });
			case "@publish" -> this.asked(() -> this.openTo(MultiplayerScope.LAN, Integer.parseInt(w[1]))) ? "published " + this.getPort() : "failed"; case "@unpublish" -> this.asked(this::unpublishServer) ? "unpublished" : "failed";
			case "stop" -> { this.halt(false); yield "Stopping the server"; } case "save-all" -> { this.did(() -> this.saveEverything(false, w.length > 1 && w[1].equals("flush"), true)); yield "Saved the game"; } default -> null;
		};
	}

	String command(String line) {
		String text = line.strip(); if (text.startsWith("/")) text = text.substring(1); 
		try { String own = this.own(text.split(" ")); return own == null ? this.say(text) : own; } catch (RuntimeException e) { LOGGER.warn("'{}' failed", text, e); return "Error executing: " + text + " (" + e.getMessage() + ")"; }
	}
}
