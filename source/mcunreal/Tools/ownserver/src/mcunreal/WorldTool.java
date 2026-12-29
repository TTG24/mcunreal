package mcunreal;

import com.mojang.serialization.Dynamic;
import com.mojang.serialization.Lifecycle;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.time.*;
import java.util.*;
import java.util.concurrent.atomic.*;
import net.minecraft.SharedConstants;
import net.minecraft.core.HolderLookup;
import net.minecraft.core.Registry;
import net.minecraft.core.RegistryAccess;
import net.minecraft.core.registries.Registries;
import net.minecraft.nbt.*;
import net.minecraft.network.chat.contents.TranslatableContents;
import net.minecraft.resources.Identifier;
import net.minecraft.resources.ResourceKey;
import net.minecraft.server.*;
import net.minecraft.server.packs.repository.*;
import net.minecraft.server.permissions.LevelBasedPermissionSet;
import net.minecraft.commands.Commands;
import net.minecraft.util.Util;
import net.minecraft.util.datafix.*;
import net.minecraft.util.filefix.*;
import net.minecraft.util.filefix.virtualfilesystem.exception.CowFSSymlinkException;
import net.minecraft.util.worldupdate.*;
import net.minecraft.world.Difficulty;
import net.minecraft.world.flag.FeatureFlags;
import net.minecraft.world.level.*;
import net.minecraft.world.level.biome.FixedBiomeSource;
import net.minecraft.world.level.chunk.ChunkGenerator;
import net.minecraft.world.level.gamerules.*;
import net.minecraft.world.level.levelgen.*;
import net.minecraft.world.level.levelgen.flat.FlatLayerInfo;
import net.minecraft.world.level.dimension.LevelStem;
import net.minecraft.world.level.storage.*;
import net.minecraft.world.level.storage.LevelDataAndDimensions.WorldDataAndGenSettings;
import net.minecraft.world.level.validation.ContentValidationException;

/**
 * The world list's helper (Gui/MCWorldRepair.cpp): Java's own WorldUpgrader, FileFixerUpper, LevelStorageSource and WorldLoader. One request on the first input line, answers as "@MC(tab)..." lines;
 * "cancel" or the end of the input cancels. Every request takes the world's session.lock first, so a world that is open anywhere is refused ("ACCESS"). A world in Paper's layout is
 * brought into Minecraft's (PaperWorld) before something is written into it; what only reads works on a copy of its small files.
 */
public class WorldTool {
	static PrintStream out;
	static final AtomicBoolean cancel = new AtomicBoolean();

	static synchronized void say(Object... parts) {
		StringBuilder sb = new StringBuilder("@MC");
		for (Object p : parts) sb.append('\t').append(String.valueOf(p).replace("\\", "\\\\").replace("\t", "\\t").replace("\r", "").replace("\n", "\\n"));
		out.print(sb.append('\n'));
		out.flush();
	}

	public static void main(String[] args) throws Exception {
		out = new PrintStream(new FileOutputStream(FileDescriptor.out), false, StandardCharsets.UTF_8);
		BufferedReader in = new BufferedReader(new InputStreamReader(System.in, StandardCharsets.UTF_8));
		String[] rq = in.readLine().split("\t", -1);
		Thread reader = new Thread(() -> {
			try { String s; while ((s = in.readLine()) != null && !s.equals("cancel")) { } } catch (IOException e) { }
			cancel.set(true);
		});
		reader.setDaemon(true);
		reader.start();
		int code = 0;
		try { run(rq[0], Path.of(rq[1]), rq[2], rq); }
		catch (ContentValidationException e) { say("SYMLINK"); }
		catch (Throwable t) { t.printStackTrace(); say("ERROR", t.toString()); code = 1; }
		say("END");
		Runtime.getRuntime().halt(code);
	}

	static void run(String cmd, Path base, String folder, String[] rq) throws Exception {
		if (!Files.isDirectory(base.resolve(folder)) || Path.of(folder).getNameCount() != 1 || folder.equals("..") || folder.equals(".")) { say("ACCESS", "no such world"); return; }
		SharedConstants.tryDetectVersion();
		boolean backupOnly = cmd.equals("backup");
		if (!backupOnly) { Bootstrap.bootStrap(); }
		LevelStorageSource source = new LevelStorageSource(base, base.resolve("backups"), LevelStorageSource.parseValidator(base.resolve("allowed_symlinks.txt")), backupOnly ? null : DataFixers.getDataFixer());
		boolean paper = !backupOnly && PaperWorld.isPaper(base.resolve(folder));
		if (paper && (cmd.equals("stem") || cmd.equals("recreate"))) { onCopy(cmd, base.resolve(folder), rq); return; }
		if (paper && cmd.equals("optimize")) try { PaperWorld.Result r = PaperWorld.convertIfNeeded(base, folder, UUID.randomUUID()); say("BACKUP", r.backupSize()); }
			catch (PaperWorld.Failed e) { e.printStackTrace(); say("CONVERTFAILED", e.getMessage()); return; }
		LevelStorageSource.LevelStorageAccess access;
		try { access = source.validateAndCreateAccess(folder); }
		catch (IOException e) { say("ACCESS", e.toString()); return; }
		try (access) {
			switch (cmd) {
				case "backup" -> backup(access);
				case "inspect" -> inspect(access);
				case "restore" -> restore(access);
				case "filefix" -> filefix(access);
				case "optimize" -> optimize(access, rq[3].equals("1"));
				case "stem" -> stem(access, rq[3].equals("1"));
				case "recreate" -> recreate(access);
				case "create" -> create(access, rq);
				default -> say("ERROR", "unknown command");
			}
		}
	}

	static boolean backup(LevelStorageSource.LevelStorageAccess access) {
		try { say("BACKUP", access.makeWorldBackup()); return true; }
		catch (Exception e) { say("BACKUPFAILED", e instanceof IOException ? new RuntimeException(e).getMessage() : String.valueOf(e.getMessage())); return false; }
	}

	static Exception issue(LevelStorageSource.LevelStorageAccess access, boolean old) {
		try { access.collectIssues(old); return null; }
		catch (IOException | NbtException | ReportedNbtException e) { return e; }
	}

	static void inspect(LevelStorageSource.LevelStorageAccess access) {
		try {
			Dynamic<?> tag = access.getUnfixedDataTag(false);
			LevelSummary s = access.fixAndGetSummaryFromTag(tag);
			LevelSummary.BackupStatus b = s.backupStatus();
			say("SUMMARY", s.isCompatible() ? 1 : 0, b.shouldBackup() ? 1 : 0, b.isSevere() ? 1 : 0, b.getTranslationKey(), s.levelVersion().minecraftVersionName(),
				DataFixers.getFileFixer().requiresFileFixing(NbtUtils.getDataVersion(tag)) ? 1 : 0, SharedConstants.getCurrentVersion().name());
		} catch (IOException | NbtException | ReportedNbtException e) {
			for (int i = 0; i < 2; i++) {
				Exception x = issue(access, i == 1);
				Instant at = access.getFileModificationTime(i == 1);
				String time = at == null ? "" : Util.localizedDateFormatter(java.time.format.FormatStyle.SHORT).format(ZonedDateTime.ofInstant(at, ZoneId.systemDefault()));
				String kind = x == null ? "none" : x instanceof FileNotFoundException || x instanceof NoSuchFileException ? "missing" : "bad";
				say("ISSUE", i, kind, x == null ? "" : x instanceof ReportedNbtException ? x.getCause().toString() : x.toString(), time);
			}
			say("BROKEN");
		}
	}

	static void restore(LevelStorageSource.LevelStorageAccess access) {
		Exception current = issue(access, false), old = issue(access, true);
		if (current == null || old != null) { say("RESTORED", 0); return; }
		if (!backup(access)) { say("RESTORED", 0); return; }
		say("RESTORED", access.restoreLevelDataFromOld() ? 1 : 0);
	}

	static void filefix(LevelStorageSource.LevelStorageAccess access) throws Exception {
		Dynamic<?> tag = access.getUnfixedDataTag(false);
		UpgradeProgress p = new UpgradeProgress();
		AtomicReference<Throwable> bad = new AtomicReference<>();
		Thread w = new Thread(() -> { try { DataFixers.getFileFixer().fix(access, tag, p); } catch (Throwable t) { bad.set(t); } });
		w.start();
		String last = "";
		while (true) {
			boolean over = !w.isAlive();
			if (cancel.get() && !p.isCanceled()) p.setCanceled();
			UpgradeProgress.FileFixStats a = p.getTotalFileFixStats(), t = p.getTypeFileFixStats(), r = p.getRunningFileFixerStats();
			Object[] now = { "FIX", a.finishedOperations(), a.totalOperations(), t.finishedOperations(), t.totalOperations(), r.finishedOperations(), r.totalOperations(), p.getType() == null ? "" : p.getType().getSerializedName() };
			String key = Arrays.toString(now);
			if (!key.equals(last)) { last = key; say(now); }
			if (over) break;
			w.join(50);
		}
		Throwable e = bad.get();
		if (e == null) say("FIXED");
		else if (e instanceof CanceledFileFixException) say("CANCELED");
		else if (e instanceof AbortedFileFixException) { e.printStackTrace(); say("ABORTED", e.getCause() instanceof CowFSSymlinkException ? "symlink" : e.getCause() instanceof FileAlreadyExistsException ? "exists" : "other"); }
		else if (e instanceof FailedCleanupFileFixException f) say("CLEANUP", f.newWorldFolderName());
		else { e.printStackTrace(); say("CRASH", e.toString()); }
	}

	// what only reads: on a copy of level.dat, the data files and the packs, so that a world that is only looked at stays as it is
	static void onCopy(String cmd, Path root, String[] rq) throws Exception {
		Path base = Files.createTempDirectory("mcworldtool"), copy = base.resolve("world");
		try {
			try (var all = Files.walk(root)) {
				for (Path p : (Iterable<Path>)all.filter(Files::isRegularFile)::iterator) {
					String r = root.relativize(p).toString().replace('\\', '/');
					if (r.equals("level.dat") || r.startsWith("mcunreal_") || r.startsWith("datapacks/") || r.startsWith("data/minecraft/") || r.startsWith("dimensions/") && r.contains("/data/")) { Files.createDirectories(copy.resolve(r).getParent()); Files.copy(p, copy.resolve(r)); }
				}
			}
			PaperWorld.convert(copy, UUID.randomUUID());
			try (LevelStorageSource.LevelStorageAccess a = new LevelStorageSource(base, base.resolve("backups"), LevelStorageSource.parseValidator(base.resolve("allowed_symlinks.txt")), DataFixers.getDataFixer()).createAccess("world")) { if (cmd.equals("stem")) stem(a, rq[3].equals("1")); else recreate(a); }
		} finally { try (var all = Files.walk(base)) { all.sorted(Comparator.reverseOrder()).forEach(p -> p.toFile().delete()); } }
	}

	// WorldOpenFlows.loadWorldStem / recreateWorldData; the file fixing has to be done already
	static WorldStem load(LevelStorageSource.LevelStorageAccess access, boolean safeMode, boolean fallback) throws Exception {
		PackRepository packs = ServerPacksSource.createPackRepository(access);
		Dynamic<?> unfixed = fallback ? access.getUnfixedDataTagWithFallback() : access.getUnfixedDataTag(false);
		int version = NbtUtils.getDataVersion(unfixed);
		if (DataFixers.getFileFixer().requiresFileFixing(version)) throw new IllegalStateException("Can't optimize world before file fixing; shouldn't be able to get here");
		Dynamic<?> tag = DataFixTypes.LEVEL.updateToCurrentVersion(DataFixers.getDataFixer(), unfixed, version);
		return load(LevelStorageSource.getPackConfig(tag, packs, safeMode), context -> {
			Registry<LevelStem> dims = context.datapackDimensions().lookupOrThrow(Registries.LEVEL_STEM);
			LevelDataAndDimensions data = LevelStorageSource.getLevelDataAndDimensions(access, tag, context.dataConfiguration(), dims, context.datapackWorldRegistries());
			return new WorldLoader.DataLoadOutput<>(data.worldDataAndGenSettings(), data.dimensions().dimensionsRegistryAccess());
		});
	}

	static WorldStem load(WorldLoader.PackConfig packs, java.util.function.Function<WorldLoader.DataLoadContext, WorldLoader.DataLoadOutput<WorldDataAndGenSettings>> data) throws Exception {
		WorldLoader.InitConfig config = new WorldLoader.InitConfig(packs, Commands.CommandSelection.INTEGRATED, LevelBasedPermissionSet.GAMEMASTER);
		return Util.<WorldStem>blockUntilDone(executor -> WorldLoader.load(config, c -> data.apply(c), WorldStem::new, Util.backgroundExecutor(), executor)).get();
	}

	// openWorldLoadLevelStem + openWorldCheckWorldStemCompatibility: does the world load, and is it customized or experimental
	static void stem(LevelStorageSource.LevelStorageAccess access, boolean safeMode) {
		try (WorldStem stem = load(access, safeMode, false)) {
			for (LevelStem l : stem.registries().compositeAccess().lookupOrThrow(Registries.LEVEL_STEM)) l.generator().validate();
			WorldDataAndGenSettings d = stem.worldDataAndGenSettings();
			say("STEM", d.genSettings().options().isOldCustomizedWorld() ? 1 : 0, d.data().worldGenSettingsLifecycle() != Lifecycle.stable() ? 1 : 0);
		} catch (Exception e) { e.printStackTrace(); say("NOSTEM", e.toString()); }
	}

	// recreateWorldData: what CreateWorldScreen.createFromExisting takes over
	static void recreate(LevelStorageSource.LevelStorageAccess access) throws Exception {
		try (WorldStem stem = load(access, false, false)) {
			WorldDataAndGenSettings d = stem.worldDataAndGenSettings();
			LevelSettings s = d.data().getLevelSettings();
			WorldOptions o = d.genSettings().options();
			ChunkGenerator g = d.genSettings().dimensions().overworld();
			String type = "", extra = "";
			if (g instanceof FlatLevelSource f) {
				type = "minecraft:flat";
				StringBuilder sb = new StringBuilder();
				for (FlatLayerInfo i : f.settings().getLayersInfo()) sb.append(sb.length() > 0 ? "," : "").append(i);
				extra = sb.append(';').append(f.settings().getBiome().unwrapKey().map(k -> k.identifier().toString()).orElse("minecraft:plains")).toString();
			} else if (g instanceof DebugLevelSource) type = "minecraft:debug_all_block_states";
			else if (g instanceof NoiseBasedChunkGenerator n) {
				type = n.stable(NoiseGeneratorSettings.AMPLIFIED) ? "minecraft:amplified" : n.stable(NoiseGeneratorSettings.LARGE_BIOMES) ? "minecraft:large_biomes" : "minecraft:normal";
				if (n.getBiomeSource() instanceof FixedBiomeSource b) { type = "minecraft:single_biome_surface"; extra = b.getNoiseBiome(0, 0, 0).unwrapKey().map(k -> k.identifier().toString()).orElse("minecraft:plains"); }
			}
			LevelStorageSource.readExistingSavedData(access, stem.registries().compositeAccess(), GameRuleMap.TYPE).result().ifPresent(rules -> { for (GameRule<?> r : rules.keySet()) rule(rules, r); });
			say("RECREATE", s.levelName(), o.seed(), o.generateStructures() ? 1 : 0, o.generateBonusChest() ? 1 : 0, s.allowCommands() ? 1 : 0, s.difficultySettings().difficulty().getId(), s.difficultySettings().hardcore() ? 1 : 0,
				s.gameType().getName(), o.isOldCustomizedWorld() ? 1 : 0, type, extra, String.join(",", s.dataConfiguration().dataPacks().getEnabled()), String.join(",", s.dataConfiguration().dataPacks().getDisabled()));
		} catch (Exception e) { e.printStackTrace(); say("NOSTEM", e.toString()); }
	}

	static <T> void rule(GameRuleMap map, GameRule<T> r) { say("RULE", r.id(), r.serialize(map.get(r))); }

	// createNewWorld for what the server's own properties cannot say (the biome of a single biome world); only in a folder without world data
	static void create(LevelStorageSource.LevelStorageAccess access, String[] a) throws Exception {
		Path root = access.getLevelDirectory().path();
		if (Files.exists(root.resolve("level.dat")) || Files.exists(root.resolve("level.dat_old"))) { say("ERROR", "the folder holds a world already"); return; }
		DataPackConfig packs = new DataPackConfig(List.of(a[13].split(",")), a[14].isEmpty() ? List.of() : List.of(a[14].split(",")));
		PackRepository repo = ServerPacksSource.createPackRepository(access);
		WorldLoader.PackConfig config = new WorldLoader.PackConfig(repo, new WorldDataConfiguration(packs, FeatureFlags.DEFAULT_FLAGS), false, true);
		try (WorldStem stem = load(config, context -> {
			HolderLookup.Provider reg = context.datapackWorldRegistries();
			WorldDimensions dims = reg.lookupOrThrow(Registries.WORLD_PRESET).getOrThrow(ResourceKey.create(Registries.WORLD_PRESET, Identifier.parse(a[11]))).value().createWorldDimensions();
			if (!a[12].isEmpty()) dims = dims.replaceOverworldGenerator(reg, new NoiseBasedChunkGenerator(new FixedBiomeSource(reg.lookupOrThrow(Registries.BIOME).getOrThrow(ResourceKey.create(Registries.BIOME, Identifier.parse(a[12])))),
				reg.lookupOrThrow(Registries.NOISE_SETTINGS).getOrThrow(NoiseGeneratorSettings.OVERWORLD)));
			WorldDimensions.Complete done = dims.bake(context.datapackDimensions().lookupOrThrow(Registries.LEVEL_STEM));
			LevelSettings settings = new LevelSettings(a[3], GameType.byName(a[4]), new LevelSettings.DifficultySettings(Difficulty.byId(Integer.parseInt(a[5])), a[6].equals("1"), false), a[7].equals("1"), context.dataConfiguration());
			WorldOptions options = new WorldOptions(WorldOptions.parseSeed(a[8]).orElse(WorldOptions.randomSeed()), a[9].equals("1"), a[10].equals("1"));
			PrimaryLevelData data = new PrimaryLevelData(settings, done.specialWorldProperty(), done.lifecycle().add(context.datapackWorldRegistries() instanceof RegistryAccess r ? r.allRegistriesLifecycle() : Lifecycle.stable()));
			return new WorldLoader.DataLoadOutput<>(new WorldDataAndGenSettings(data, new WorldGenSettings(options, dims)), done.dimensionsRegistryAccess());
		})) {
			WorldDataAndGenSettings d = stem.worldDataAndGenSettings();
			LevelStorageSource.writeWorldGenSettings(stem.registries().compositeAccess(), root, d.genSettings());
			WorldGenSettings g = LevelStorageSource.readExistingSavedData(access, stem.registries().compositeAccess(), WorldGenSettings.TYPE).getOrThrow(); // read back the way the server will
			String biome = g.dimensions().overworld().getBiomeSource() instanceof FixedBiomeSource b ? b.getNoiseBiome(0, 0, 0).unwrapKey().map(k -> k.identifier().toString()).orElse("") : "";
			if (!biome.equals(a[12])) throw new IllegalStateException("written settings read back as '" + biome + "'");
			access.saveDataTag(d.data());
			say("CREATED", g.options().seed(), biome);
		}
	}

	static void optimize(LevelStorageSource.LevelStorageAccess access, boolean eraseCache) throws Exception {
		RegistryAccess.Frozen registries;
		try (WorldStem stem = load(access, false, true)) {
			registries = stem.registries().compositeAccess();
			if (cancel.get()) { say("CANCELED"); return; }
			access.saveDataTag(stem.worldDataAndGenSettings().data());
		} catch (Exception e) { e.printStackTrace(); say("NOSTEM", e.toString()); return; }
		try (WorldUpgrader up = new WorldUpgrader(access, DataFixers.getDataFixer(), registries, eraseCache, false)) {
			List<ResourceKey<Level>> levels = new ArrayList<>(up.levels());
			String last = "";
			while (true) {
				boolean over = up.isFinished();
				if (cancel.get()) { up.cancel(); say("CANCELED"); return; }
				List<Object> now = new ArrayList<>(List.of("OPT", up.getStatus().getContents() instanceof TranslatableContents c ? c.getKey() : "", up.getTotalChunks(), up.getConverted(), up.getSkipped(), up.getTotalProgress()));
				for (ResourceKey<Level> l : levels) { now.add(l.identifier()); now.add(up.dimensionProgress(l)); }
				String key = now.toString();
				if (!key.equals(last)) { last = key; say(now.toArray()); }
				if (over) break;
				Thread.sleep(50);
			}
			say("OPTIMIZED");
		}
	}
}
