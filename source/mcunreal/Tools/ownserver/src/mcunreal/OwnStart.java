package mcunreal;

import com.mojang.logging.LogUtils;
import com.mojang.serialization.Dynamic;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.Executor;
import net.minecraft.*;
import net.minecraft.commands.Commands;
import net.minecraft.core.registries.*;
import net.minecraft.resources.Identifier;
import net.minecraft.server.*;
import net.minecraft.server.packs.repository.*;
import net.minecraft.server.permissions.LevelBasedPermissionSet;
import net.minecraft.util.Util;
import net.minecraft.util.datafix.DataFixers;
import net.minecraft.util.worldupdate.UpgradeProgress;
import net.minecraft.world.flag.*;
import net.minecraft.world.level.*;
import net.minecraft.world.level.gamerules.*;
import net.minecraft.world.level.levelgen.*;
import net.minecraft.world.level.storage.*;
import org.jspecify.annotations.Nullable;

/**
 * Opens the world that server.properties names, in the folder that holds the worlds. Two ways in: "java mcunreal.OwnStart" with the plain game, and Begin.now() from inside a mod loader
 * (Fabric, NeoForge or Forge), which has started the game itself and has loaded its mods by then (mods/ServerDoor).
 */
public final class OwnStart {
	private final OwnSettings settings; private final Set<String> asked; private final Path worlds = Path.of("").toAbsolutePath(); private LevelStorageSource.LevelStorageAccess folder; private PackRepository packs; private @Nullable Dynamic<?> saved; // null: a new world

	private OwnStart(OwnSettings settings, Set<String> asked) { this.settings = settings; this.asked = asked; }

	public static void main(String[] args) { SharedConstants.tryDetectVersion(); CrashReport.preload(); run(args, true); }

	/** Bare: nothing of the game has been set up yet. Comes back as soon as the world runs on its own thread. */
	public static void run(String[] args, boolean bare) {
		try {
			ServerDoorHooks.renumber(); String tables = System.getProperty("mcunreal.tables", ""); if (!tables.isEmpty()) { if (bare) { Bootstrap.bootStrap(); Bootstrap.validate(); Util.startTimerHackThread(); } tables(Path.of(tables)); return; }
			OwnStart start = new OwnStart(new OwnSettings(Path.of("server.properties")), Set.of(args)); ConsoleLink link = new ConsoleLink(start.settings.world.rconPort, start.settings.world.rconPassword); // the line first: a second server for the same port ends here
			if (bare) { Bootstrap.bootStrap(); Bootstrap.validate(); Util.startTimerHackThread(); } HeapKeeper.start(); start.open(link);
		} catch (PaperWorld.Failed e) { OwnServer.LOGGER.error("The world could not be converted and was left as it is", e); System.out.println("MCOWN CONVERTFAILED\t" + String.valueOf(e.getMessage()).replaceAll("\\s", " ")); end(3); }
		catch (Throwable t) { OwnServer.LOGGER.error(LogUtils.FATAL_MARKER, "Failed to start the minecraft server", t); end(1); }
	}

	/** Only what the game has to know about the mods. What an item is comes with the data packs, and what a creature is only a world can tell: so an empty one is opened for a moment, in a folder that the game takes away again. It ends the program. */
	private static void tables(Path to) throws Exception {
		Thread late = new Thread(() -> { try { Thread.sleep(90_000); } catch (InterruptedException e) { return; } System.out.println("MCOWN LEARNFAILED\tit takes too long"); end(0); }, "Not for ever"); late.setDaemon(true); late.start();
		Files.createDirectories(to); Path at = Files.createTempDirectory(to, "world"), file = at.resolve("server.properties"); Files.writeString(file, "level-name=empty\nlevel-type=minecraft\\:flat\ngenerator-settings={\"layers\":[],\"biome\":\"minecraft:the_void\"}\ngenerate-structures=false\nonline-mode=false\nview-distance=2\nmcunreal-services=false\n");
		OwnStart t = new OwnStart(new OwnSettings(file), Set.of()); t.folder = new LevelStorageSource(at, at.resolve("backups"), LevelStorageSource.parseValidator(at.resolve("none.txt")), DataFixers.getDataFixer()).validateAndCreateAccess("empty"); t.packs = ServerPacksSource.createPackRepository(t.folder); WorldStem world = t.load(); mcunreal.tables.Tables.write(to);
		Services services = OwnServices.create(t.settings, at.toFile()); ServerDoorHooks.running(MinecraftServer.spin(thread -> new OwnServer(thread, t.folder, t.packs, world, Optional.empty(), t.settings, services, null) { @Override void learned() { mcunreal.tables.Learned.write(this, to); end(0); } }));
	}

	static void end(int code) { System.out.flush(); org.apache.logging.log4j.LogManager.shutdown(); Runtime.getRuntime().halt(code); }

	private void open(ConsoleLink link) throws Exception {
		String name = this.settings.world.levelName; if (!Path.of(name).equals(Path.of(name).getFileName()) || name.startsWith("..") || name.equals(".")) throw new IllegalArgumentException("not a world folder: " + name);
		PaperWorld.Result changed = PaperWorld.convertIfNeeded(this.worlds, name, this.settings.profile().id()); if (changed != null) System.out.println("MCOWN CONVERTED\t" + changed.backup() + "\t" + changed.backupSize()); // a world of the old Paper server
		this.folder = new LevelStorageSource(this.worlds, this.worlds.resolve("backups"), LevelStorageSource.parseValidator(this.worlds.resolve("allowed_symlinks.txt")), DataFixers.getDataFixer()).validateAndCreateAccess(name); if (this.folder.hasWorldData()) this.saved = this.read();
		this.packs = ServerPacksSource.createPackRepository(this.folder); WorldStem world = this.load(); WorldData data = world.worldDataAndGenSettings().data(); this.folder.saveDataTag(data);
		Optional<GameRules> rules = this.rules(data.enabledFeatures()); Services services = OwnServices.create(this.settings, this.worlds.toFile()); OwnServer server = MinecraftServer.spin(thread -> new OwnServer(thread, this.folder, this.packs, world, rules, this.settings, services, link));
		ServerDoorHooks.running(server); Runtime.getRuntime().addShutdownHook(new Thread(() -> server.halt(true), "Save at the end")); this.listen(server);
	}

	private Dynamic<?> read() throws Exception { // what is saved, brought up to this version
		Dynamic<?> old = this.folder.getUnfixedDataTagWithFallback(); LevelSummary about = this.folder.fixAndGetSummaryFromTag(old); if (!about.isCompatible() || about.requiresManualConversion()) throw new IllegalStateException("This world was created by an incompatible version."); return DataFixers.getFileFixer().fix(this.folder, old, new UpgradeProgress());
	}

	private WorldStem load() throws Exception {
		boolean safe = this.asked.contains("--safeMode"); WorldDataConfiguration fresh = new WorldDataConfiguration(this.settings.world.initialDataPackConfiguration, FeatureFlags.DEFAULT_FLAGS); WorldLoader.PackConfig with = this.saved == null ? new WorldLoader.PackConfig(this.packs, fresh, safe, true) : LevelStorageSource.getPackConfig(this.saved, this.packs, safe);
		WorldLoader.InitConfig config = new WorldLoader.InitConfig(with, Commands.CommandSelection.INTEGRATED, LevelBasedPermissionSet.GAMEMASTER); return Util.<WorldStem>blockUntilDone((Executor here) -> WorldLoader.load(config, c -> this.saved == null ? this.fresh(c) : this.again(c), WorldStem::new, Util.backgroundExecutor(), here)).get();
	}

	private WorldLoader.DataLoadOutput<LevelDataAndDimensions.WorldDataAndGenSettings> again(WorldLoader.DataLoadContext c) {
		LevelDataAndDimensions d = LevelStorageSource.getLevelDataAndDimensions(this.folder, this.saved, c.dataConfiguration(), c.datapackDimensions().lookupOrThrow(Registries.LEVEL_STEM), c.datapackWorldRegistries()); return new WorldLoader.DataLoadOutput<>(d.worldDataAndGenSettings(), d.dimensions().dimensionsRegistryAccess());
	}

	private WorldLoader.DataLoadOutput<LevelDataAndDimensions.WorldDataAndGenSettings> fresh(WorldLoader.DataLoadContext c) { // as the page for new worlds wants it
		var p = this.settings.world; String title = this.settings.text("level-display-name", ""); var difficulty = new LevelSettings.DifficultySettings(p.difficulty.get(), p.hardcore, false); LevelSettings how = new LevelSettings(title.isEmpty() ? p.levelName : title, p.gameMode.get(), difficulty, this.settings.commands != null && this.settings.commands, c.dataConfiguration());
		WorldDimensions chosen = ServerDoorHooks.withModWorlds(p.createDimensions(c.datapackWorldRegistries()), c.datapackWorldRegistries()); WorldDimensions.Complete all = chosen.bake(c.datapackDimensions().lookupOrThrow(Registries.LEVEL_STEM)); PrimaryLevelData data = new PrimaryLevelData(how, all.specialWorldProperty(), all.lifecycle().add(c.datapackWorldRegistries().allRegistriesLifecycle()));
		return new WorldLoader.DataLoadOutput<>(new LevelDataAndDimensions.WorldDataAndGenSettings(data, new WorldGenSettings(p.worldOptions.withBonusChest(this.asked.contains("--bonusChest")), chosen)), all.dimensionsRegistryAccess());
	}

	private Optional<GameRules> rules(FeatureFlagSet features) { // "name=value,name=value" of the page for new worlds; a world that is saved keeps its own
		String text = this.settings.text("gamerules", ""); if (text.isBlank()) return Optional.empty(); GameRules rules = new GameRules(features);
		for (String one : text.split(",")) { String[] p = one.split("=", 2); Identifier id = Identifier.tryParse(p[0].strip()); GameRule<?> rule = id == null || p.length < 2 ? null : BuiltInRegistries.GAME_RULE.getValue(id); if (rule == null) OwnServer.LOGGER.warn("There is no game rule '{}'", one); else set(rules, rule, p[1].strip()); }
		return Optional.of(rules);
	}
	private static <T> void set(GameRules rules, GameRule<T> rule, String value) { rule.deserialize(value).resultOrPartial(why -> OwnServer.LOGGER.warn("Game rule {}: {}", rule.id(), why)).ifPresent(v -> rules.set(rule, v, null)); }

	private void listen(OwnServer server) { // what is typed; when the pipe closes the game is gone, and its world ends with it
		Thread t = new Thread(() -> {
			try (BufferedReader in = new BufferedReader(new InputStreamReader(System.in, StandardCharsets.UTF_8))) { for (String line = in.readLine(); line != null; line = in.readLine()) if (!line.isBlank()) { String answer = server.command(line); if (!answer.isEmpty()) OwnServer.LOGGER.info("{}", answer); } } catch (IOException e) { OwnServer.LOGGER.warn("Nothing more can be typed: {}", e.toString()); }
			if (this.settings.stopWithInput && server.isRunning()) { OwnServer.LOGGER.info("The game is gone, saving and stopping"); server.halt(false); }
		}, "Typed commands"); t.setDaemon(true); t.start();
	}
}
