// MCWorldRepair.cpp, see MCWorldRepair.h.
#include "Gui/MCWorldRepair.h"
#include "Net/MCProtocol.h"
#include "Gui/MCMainMenu.h"
#include "Gui/MCOptimizeWorldScreen.h"
#include "Gui/MCLoadingScreens.h" // FMCGenericMessageScreen
#include "Gui/MCGuiDraw.h"
#include "Gui/MCHud.h"            // GMCHud.Toasts
#include "Gui/MCTooltip.h"        // MCLang
#include "Net/MCOwnServer.h"
#include "Sound/MCSoundManager.h"
#include "MCUnreal.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

// ---------------------------------------------------------------------------
// The helper: tools/ownserver/src/mcunreal/WorldTool.java, part of mcownserver.jar, on Minecraft's own server code. The source below is the same helper for the Paper server
// (-mcpaper) and goes with it:
// Java's own WorldUpgrader, FileFixerUpper, LevelStorageSource and WorldLoader, run out of the bundled server's jar.
// One request on its first input line, answers as "@MC<tab>..." lines; "cancel" or the end of the input cancels. Every request
// takes the world's session.lock first, so a world that is open anywhere is refused ("ACCESS").
// ---------------------------------------------------------------------------
static const ANSICHAR* const GMCWRToolSource =
	R"JAVA(import com.mojang.serialization.Dynamic;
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
import net.minecraft.world.level.levelgen.flat.FlatLevelGeneratorSettings;
import net.minecraft.world.level.dimension.LevelStem;
import net.minecraft.world.level.storage.*;
import net.minecraft.world.level.storage.LevelDataAndDimensions.WorldDataAndGenSettings;
import net.minecraft.world.level.validation.ContentValidationException;

public class MCWorldTool {
	static PrintStream out;
	static final AtomicBoolean cancel = new AtomicBoolean();

	static synchronized void say(Object... parts) {
		StringBuilder sb = new StringBuilder("@MC");
		for (Object p : parts) sb.append('\t').append(String.valueOf(p).replace("\\", "\\\\").replace("\t", "\\t").replace("\r", "").replace("\n", "\\n"));
		out.print(sb.append('\n'));
		out.flush();
	}

	public static void main(String[] args) throws Exception {
		System.setProperty("paper.disableMigrationDelay", "true");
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

	// The bundled server keeps the seed, the generator and the game rules below the dimension's folder, Java below the world's. Its Main moves them before it
	// reads a world; without that the settings of a world made or upgraded by Java are not found and the seed is a random one.
	static void migrate(LevelStorageSource.LevelStorageAccess access, HolderLookup.Provider registries) throws IOException {
		io.papermc.paper.world.migration.WorldFolderMigration.migrateStartupWorld(access, registries, access.getLevelId(), LevelStem.OVERWORLD, Level.OVERWORLD);
	}

	// WorldOpenFlows.loadWorldStem / recreateWorldData; the file fixing has to be done already
	static WorldStem load(LevelStorageSource.LevelStorageAccess access, boolean safeMode, boolean fallback) throws Exception {
		PackRepository packs = ServerPacksSource.createPackRepository(access);
		Dynamic<?> unfixed = fallback ? access.getUnfixedDataTagWithFallback() : access.getUnfixedDataTag(false);
		int version = NbtUtils.getDataVersion(unfixed);
		if (DataFixers.getFileFixer().requiresFileFixing(version)) throw new IllegalStateException("Can't optimize world before file fixing; shouldn't be able to get here");
		Dynamic<?> tag = DataFixTypes.LEVEL.updateToCurrentVersion(DataFixers.getDataFixer(), unfixed, version);
		return load(LevelStorageSource.getPackConfig(tag, packs, safeMode), context -> {
			try { migrate(access, context.datapackWorldRegistries()); } catch (IOException e) { throw new UncheckedIOException(e); }
			Registry<LevelStem> dims = context.datapackDimensions().lookupOrThrow(Registries.LEVEL_STEM);
			LevelDataAndDimensions data = LevelStorageSource.getLevelDataAndDimensions(access, tag, context.dataConfiguration(), dims, context.datapackWorldRegistries(), Level.OVERWORLD);
			return new WorldLoader.DataLoadOutput<>(data.worldDataAndGenSettings(), data.dimensions().dimensionsRegistryAccess());
		});
	}

)JAVA"
	R"JAVA(	static WorldStem load(WorldLoader.PackConfig packs, java.util.function.Function<WorldLoader.DataLoadContext, WorldLoader.DataLoadOutput<WorldDataAndGenSettings>> data) throws Exception {
		WorldLoader.InitConfig config = new WorldLoader.InitConfig(packs, Commands.CommandSelection.INTEGRATED, LevelBasedPermissionSet.GAMEMASTER);
		return Util.<WorldStem>blockUntilDone(executor -> WorldLoader.load(config, c -> data.apply(c), WorldStem::new, Util.backgroundExecutor(), executor)).get();
	}

	// data.worldGenSettingsLifecycle() != stable; Paper itself always adds a chat type, that registry does not count
	static boolean unstable(WorldStem stem) {
		return stem.registries().compositeAccess().registries().anyMatch(r -> !r.key().equals(Registries.CHAT_TYPE) && r.value().registryLifecycle() != Lifecycle.stable());
	}

	// openWorldLoadLevelStem + openWorldCheckWorldStemCompatibility: does the world load, and is it customized or experimental
	static void stem(LevelStorageSource.LevelStorageAccess access, boolean safeMode) {
		try (WorldStem stem = load(access, safeMode, false)) {
			for (LevelStem l : stem.registries().compositeAccess().lookupOrThrow(Registries.LEVEL_STEM)) l.generator().validate();
			WorldDataAndGenSettings d = stem.worldDataAndGenSettings();
			say("STEM", d.genSettings().options().isOldCustomizedWorld() ? 1 : 0, unstable(stem) ? 1 : 0);
		} catch (Exception e) { e.printStackTrace(); say("NOSTEM", e.toString()); }
	}

	// recreateWorldData: what CreateWorldScreen.createFromExisting takes over
	static void recreate(LevelStorageSource.LevelStorageAccess access) throws Exception {
		if (Files.isRegularFile(access.getDimensionPath(Level.OVERWORLD).resolve("data/minecraft/world_gen_settings.dat"))) { recreateFrom(access); return; }
		Path root = access.getLevelDirectory().path(), base = Files.createTempDirectory("mcworldtool"), copy = base.resolve("world"); // reading must not move the files of a world in Java's layout
		try {
			Files.createDirectories(copy.resolve("dimensions/minecraft/overworld")); // the sign of Java's layout
			for (String part : new String[] { "level.dat", "data", "datapacks" }) if (Files.exists(root.resolve(part))) try (var all = Files.walk(root.resolve(part))) { for (Path p : (Iterable<Path>)all::iterator) Files.copy(p, copy.resolve(root.relativize(p).toString()), StandardCopyOption.REPLACE_EXISTING); }
			try (LevelStorageSource.LevelStorageAccess a = new LevelStorageSource(base, base.resolve("backups"), LevelStorageSource.parseValidator(base.resolve("allowed_symlinks.txt")), DataFixers.getDataFixer()).createAccess("world")) { recreateFrom(a); }
		} finally { try (var all = Files.walk(base)) { all.sorted(Comparator.reverseOrder()).forEach(p -> p.toFile().delete()); } }
	}

	static void recreateFrom(LevelStorageSource.LevelStorageAccess access) {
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
				sb.append(';').append(f.settings().getBiome().unwrapKey().map(k -> k.identifier().toString()).orElse("minecraft:plains"));
				com.google.gson.JsonObject j = FlatLevelGeneratorSettings.CODEC.encodeStart(stem.registries().compositeAccess().createSerializationContext(com.mojang.serialization.JsonOps.INSTANCE), f.settings()).getOrThrow().getAsJsonObject();
				sb.append(';').append(f.settings().structureOverrides().map(h -> h.stream().map(x -> x.unwrapKey().map(k -> k.identifier().toString()).orElse("")).collect(java.util.stream.Collectors.joining(","))).orElse("*"));
				extra = sb.append(';').append(j.has("lakes") && j.get("lakes").getAsBoolean() ? 1 : 0).append(';').append(j.has("features") && j.get("features").getAsBoolean() ? 1 : 0).toString();
			} else if (g instanceof DebugLevelSource) type = "minecraft:debug_all_block_states";
			else if (g instanceof NoiseBasedChunkGenerator n) {
				type = n.stable(NoiseGeneratorSettings.AMPLIFIED) ? "minecraft:amplified" : n.stable(NoiseGeneratorSettings.LARGE_BIOMES) ? "minecraft:large_biomes" : "minecraft:normal";
				if (n.getBiomeSource() instanceof FixedBiomeSource b) { type = "minecraft:single_biome_surface"; extra = b.getNoiseBiome(0, 0, 0).unwrapKey().map(k -> k.identifier().toString()).orElse("minecraft:plains"); }
			}
			LevelStorageSource.readExistingSavedData(access, Level.OVERWORLD, stem.registries().compositeAccess(), GameRuleMap.TYPE).result().ifPresent(rules -> { for (GameRule<?> r : rules.keySet()) rule(rules, r); });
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
			if (a.length > 15 && !a[15].isEmpty()) dims = dims.replaceOverworldGenerator(reg, new FlatLevelSource(FlatLevelGeneratorSettings.CODEC.parse(reg.createSerializationContext(com.mojang.serialization.JsonOps.INSTANCE), com.google.gson.JsonParser.parseString(a[15])).getOrThrow()));
			WorldDimensions.Complete done = dims.bake(context.datapackDimensions().lookupOrThrow(Registries.LEVEL_STEM));
			LevelSettings settings = new LevelSettings(a[3], GameType.byName(a[4]), new LevelSettings.DifficultySettings(Difficulty.byId(Integer.parseInt(a[5])), a[6].equals("1"), false), a[7].equals("1"), context.dataConfiguration());
			WorldOptions options = new WorldOptions(WorldOptions.parseSeed(a[8]).orElse(WorldOptions.randomSeed()), a[9].equals("1"), a[10].equals("1"));
			PrimaryLevelData data = new PrimaryLevelData(settings, done.specialWorldProperty(), done.lifecycle().add(context.datapackWorldRegistries() instanceof RegistryAccess r ? r.allRegistriesLifecycle() : Lifecycle.stable()));
			return new WorldLoader.DataLoadOutput<>(new WorldDataAndGenSettings(data, new WorldGenSettings(options, dims)), done.dimensionsRegistryAccess());
		})) {
			WorldDataAndGenSettings d = stem.worldDataAndGenSettings();
			LevelStorageSource.writeWorldGenSettings(stem.registries().compositeAccess(), access.getDimensionPath(Level.OVERWORLD), d.genSettings());
			WorldGenSettings g = LevelStorageSource.readExistingSavedData(access, Level.OVERWORLD, stem.registries().compositeAccess(), WorldGenSettings.TYPE).getOrThrow(); // read back the way the server will
			String biome = !(g.dimensions().overworld() instanceof FlatLevelSource) && g.dimensions().overworld().getBiomeSource() instanceof FixedBiomeSource b ? b.getNoiseBiome(0, 0, 0).unwrapKey().map(k -> k.identifier().toString()).orElse("") : "";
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
)JAVA";

struct FMCWRJob
{
	FProcHandle Proc; void* OutRead = nullptr; void* InWrite = nullptr; TArray<uint8> Buf; bool bEnd = false;
	TFunction<void(const TArray<FString>&)> Line; // one answer; the first field is its name
	TFunction<void()> Over;                       // the process is gone
};
static TUniquePtr<FMCWRJob> GMCWRJob;

static FString MCWR_Base() { return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("BundledServer")); }

static void MCWR_Send(const FString& Line)
{
	if (!GMCWRJob || !GMCWRJob->InWrite) return;
	const FTCHARToUTF8 U(*(Line + TEXT("\n"))); FPlatformProcess::WritePipe(GMCWRJob->InWrite, reinterpret_cast<const uint8*>(U.Get()), U.Length());
}

static bool MCWR_Run(const FString& Command, const FString& Folder, const TArray<FString>& More, TFunction<void(const TArray<FString>&)> Line, TFunction<void()> Over)
{
	if (GMCWRJob || MCMenu_OwnServerRunning()) return false;
	FString Java, Classpath; if (!MCMenu_ServerFiles(Java, Classpath)) return false;
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("WorldTool")); IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile(); PF.CreateDirectoryTree(*Dir);
	const bool bPaper = MCOwnServer::IsPaper(); IFileManager::Get().Delete(*(Dir / TEXT("MCWorldTool.java")), false, true, true);
	if ((bPaper && !FFileHelper::SaveStringToFile(FString(ANSI_TO_TCHAR(GMCWRToolSource)), *(Dir / TEXT("MCWorldTool.java")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		|| !FFileHelper::SaveStringToFile(FString::Printf(TEXT("-cp \"%s\""), *Classpath.Replace(TEXT("\\"), TEXT("/"))), *(Dir / TEXT("cp.args")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
	void* OutRead = nullptr; void* OutWrite = nullptr; void* InRead = nullptr; void* InWrite = nullptr;
	if (!FPlatformProcess::CreatePipe(OutRead, OutWrite)) return false;
	if (!FPlatformProcess::CreatePipe(InRead, InWrite, /*bWritePipeLocal=*/true)) { FPlatformProcess::ClosePipe(OutRead, OutWrite); return false; }
	uint32 Pid = 0; TUniquePtr<FMCWRJob> J = MakeUnique<FMCWRJob>();
	J->Proc = FPlatformProcess::CreateProc(*Java, bPaper ? TEXT("-Xmx2G @cp.args MCWorldTool.java") : TEXT("-Xmx2G --enable-native-access=ALL-UNNAMED --sun-misc-unsafe-memory-access=allow @cp.args mcunreal.WorldTool"), false, true, true, &Pid, 0, *Dir, OutWrite, InRead);
	FPlatformProcess::ClosePipe(InRead, OutWrite); // the child has its own copies; its output ends with it
	if (!J->Proc.IsValid()) { FPlatformProcess::ClosePipe(OutRead, InWrite); return false; }
	J->OutRead = OutRead; J->InWrite = InWrite; J->Line = MoveTemp(Line); J->Over = MoveTemp(Over); GMCWRJob = MoveTemp(J);
	FString Request = Command + TEXT("\t") + MCWR_Base() + TEXT("\t") + Folder; for (const FString& M : More) Request += TEXT("\t") + M.Replace(TEXT("\t"), TEXT(" ")).Replace(TEXT("\n"), TEXT(" "));
	MCWR_Send(Request); UE_LOG(LogMCUnreal, Log, TEXT("WORLD TOOL: %s '%s' (PID %u)"), *Command, *Folder, Pid);
	return true;
}

static void MCWR_TickJob()
{
	if (!GMCWRJob) return;
	const bool bRunning = FPlatformProcess::IsProcRunning(GMCWRJob->Proc); // asked before the last read, so nothing is lost
	TArray<uint8> New; while (FPlatformProcess::ReadPipeToArray(GMCWRJob->OutRead, New) && New.Num()) { GMCWRJob->Buf.Append(New); New.Reset(); }
	TArray<TArray<FString>> Lines; int32 From = 0;
	for (int32 i = 0; i < GMCWRJob->Buf.Num(); ++i) if (GMCWRJob->Buf[i] == '\n')
	{
		const FString L = FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(GMCWRJob->Buf.GetData() + From), i - From); From = i + 1; const int32 At = L.Find(TEXT("@MC\t"), ESearchCase::CaseSensitive); if (At == INDEX_NONE) continue;
		TArray<FString> F; F.AddDefaulted(); const FString R = L.Mid(At + 4).Replace(TEXT("\r"), TEXT(""));
		for (int32 k = 0; k < R.Len(); ++k) { if (R[k] == TEXT('\t')) F.AddDefaulted(); else if (R[k] == TEXT('\\') && k + 1 < R.Len()) { ++k; F.Last().AppendChar(R[k] == TEXT('t') ? TEXT('\t') : R[k] == TEXT('n') ? TEXT('\n') : R[k]); } else F.Last().AppendChar(R[k]); }
		Lines.Add(MoveTemp(F));
	}
	GMCWRJob->Buf.RemoveAt(0, From);
	const TFunction<void(const TArray<FString>&)> Line = GMCWRJob->Line; // an answer may drop the job's callbacks (cancel)
	for (const TArray<FString>& F : Lines)
	{
		if (F[0] == TEXT("END")) { GMCWRJob->bEnd = true; continue; }
		if (F[0] != TEXT("OPT") && F[0] != TEXT("FIX")) UE_LOG(LogMCUnreal, Log, TEXT("WORLD TOOL: %s"), *FString::Join(F, TEXT(" | ")).Left(400));
		if (GMCWRJob->Line) Line(F);
	}
	if (bRunning) return;
	const TUniquePtr<FMCWRJob> J = MoveTemp(GMCWRJob); FPlatformProcess::ClosePipe(J->OutRead, nullptr); FPlatformProcess::ClosePipe(nullptr, J->InWrite); FPlatformProcess::CloseProc(J->Proc);
	if (!J->bEnd) UE_LOG(LogMCUnreal, Warning, TEXT("WORLD TOOL: ended without an answer"));
	if (J->Over) J->Over();
}

bool MCWorldRepair_Busy() { return GMCWRJob.IsValid(); }
void MCWorldRepair_Shutdown() // it cancels at the end of its input and leaves the world whole
{
	if (!GMCWRJob || !GMCWRJob->InWrite) return; FPlatformProcess::ClosePipe(nullptr, GMCWRJob->InWrite); GMCWRJob->InWrite = nullptr;
	for (int32 i = 0; i < 150 && FPlatformProcess::IsProcRunning(GMCWRJob->Proc); ++i) FPlatformProcess::Sleep(0.1f); // it may be ended together with this process: time to finish the chunk
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------
FMCRichText MCRichArgs(const TCHAR* Key, const TArray<FMCRichText>& Args, const FMCTextRun& Style)
{
	FMCRichText Out; const FString S = MCLang(Key); FString Part; int32 Next = 0;
	auto Flush = [&] { if (Part.IsEmpty()) return; FMCTextRun R = Style; R.Text = Part; Out.Add(MoveTemp(R)); Part.Reset(); };
	for (int32 i = 0; i < S.Len(); ++i)
	{
		if (S[i] != TEXT('%') || i + 1 >= S.Len()) { Part.AppendChar(S[i]); continue; }
		if (S[i + 1] == TEXT('%')) { Part.AppendChar(TEXT('%')); ++i; continue; }
		int32 k = i + 1, N = 0; while (k < S.Len() && FChar::IsDigit(S[k])) N = N * 10 + (S[k++] - TEXT('0'));
		int32 Arg = INDEX_NONE; if (k == i + 1 && S[k] == TEXT('s')) Arg = Next++; else if (k + 1 < S.Len() && S[k] == TEXT('$') && S[k + 1] == TEXT('s')) { Arg = N - 1; ++k; }
		if (!Args.IsValidIndex(Arg)) { Part.AppendChar(S[i]); continue; }
		Flush(); i = k;
		for (FMCTextRun R : Args[Arg]) { if (!R.bHasColor && Style.bHasColor) { R.bHasColor = true; R.Color = Style.Color; } R.bBold |= Style.bBold; R.bItalic |= Style.bItalic; Out.Add(MoveTemp(R)); } // an argument inherits the style around it
	}
	Flush(); return Out;
}
static FMCRichText MCWR_Colored(const FString& S, int32 Rgb) { FMCRichText R = MCPlainText(S); for (FMCTextRun& T : R) { T.bHasColor = true; T.Color = Rgb & 0xFFFFFF; } return R; }
static FMCRichText MCWR_Key(const TCHAR* Key) { return MCPlainText(MCLang(Key)); }
static FMCRichText MCWR_Num(const TCHAR* Key, int64 N) { return MCRichArgs(Key, { MCPlainText(LexToString(N)) }); }

static const int32 GMCWRGray = 0xAAAAAA, GMCWRRed = 0xFF5555, GMCWRGreen = 0x55FF55; // ChatFormatting GRAY, RED, GREEN
static const TCHAR* const GMCWRBugs = MC_PUBLIC ? TEXT("https://mcunreal.sommnas.org/feedback#bug") : TEXT("https://aka.ms/snapshotbugs?ref=game");  // CommonLinks.SNAPSHOT_BUGS_FEEDBACK
static const TCHAR* const GMCWRSymlinks = TEXT("https://aka.ms/MinecraftSymLinks");  // CommonLinks.SYMLINK_HELP

static void MCWR_Toast(int32 Id, const FMCRichText& Title, const FMCRichText& Text) { GMCHud.Toasts.AddSystemToast(Id, Title, Text, -1); }
void MCWorldRepair_AccessFailure(const FString& Folder) { MCWR_Toast(MCToastId::WorldAccessFailure, MCWR_Key(TEXT("selectWorld.access_failure")), MCPlainText(Folder)); } // SystemToast.onWorldAccessFailure
void MCWorldRepair_DeleteFailure(const FString& Folder) { MCWR_Toast(MCToastId::WorldAccessFailure, MCWR_Key(TEXT("selectWorld.delete_failure")), MCPlainText(Folder)); } // SystemToast.onWorldDeleteFailure

// ---------------------------------------------------------------------------
// The screens. One is open at a time; its buttons put a number into Answer and OnAnswer runs after the click has returned,
// so an answer may open the next screen.
// ---------------------------------------------------------------------------
struct FMCWRFile { FMCRichText Time, Text; bool bNone = false, bMissing = false; }; // collectIssues of level.dat / level.dat_old
struct FMCWRState
{
	enum class EPage : uint8 { None, Message, Waiting, Optimize, FileFix, Aborted, Recover, Alert, Confirm, Backup, Link, Notice };
	EPage Page = EPage::None, Under = EPage::None; // Under: the screen a link question returns to
	int32 W = 427, H = 240, Answer = INDEX_NONE; TFunction<void(int32)> OnAnswer;
	FMCGenericMessageScreen Message; FMCGenericWaitingScreen Waiting; FMCAlertScreen Alert; FMCConfirmScreen Confirm; FMCBackupConfirmScreen Backup; FMCConfirmLinkScreen Link; FMCNoticeWithLinkScreen Notice; FMCOptimizeWorldScreen Optimize;
	int32 Fix[6] = {}; FString FixType; bool bFixCancel = false; FMCRichText FixTitle; // UpgradeProgress
	FMCWRFile Files[2]; FString Folder; FMCFocusNav Nav; bool bKeyboard = false;       // RecoverWorldDataScreen (and the focus of FileFixerProgressScreen)
	TFunction<void()> Later; double LaterUntil = 0;                                    // the action that waits for the world to be free
};
static FMCWRState GMCWR;
using EMCWRPage = FMCWRState::EPage;

static void MCWR_Show(EMCWRPage P, TFunction<void(int32)> OnAnswer = nullptr) { GMCWR.Page = P; GMCWR.Answer = INDEX_NONE; GMCWR.OnAnswer = MoveTemp(OnAnswer); GMCWR.Nav.Focused = -1; GMCWR.bKeyboard = false; }
bool MCWorldRepair_IsOpen() { return GMCWR.Page != EMCWRPage::None; }
static void MCWR_Close() { MCWR_Show(EMCWRPage::None); }
static void MCWR_ToTitle() { MCWR_Close(); GMCMenuScreen = EMCMenuScreen::Title; } // gui.setScreen(null) without a level
static void MCWR_ShowMessage(const TCHAR* Key) { GMCWR.Message.Title = MCWR_Key(Key); MCWR_Show(EMCWRPage::Message); }

// Answers: 0 the button (or escape where Java runs the callback), 1 escape = Screen.onClose = the title screen.
static void MCWR_ShowAlert(const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Ok, bool bEsc, TFunction<void()> Done)
{
	FMCAlertScreen& A = GMCWR.Alert; A.Open(GMCWR.W, GMCWR.H); A.bKeyboardNav = false; A.Title = Title; A.Message = Text; A.OkText = A.OkButton.Text = MCWR_Key(Ok); A.bShouldCloseOnEsc = bEsc; A.Callback = [] { GMCWR.Answer = 0; }; A.OnClose = [] { GMCWR.Answer = 1; };
	MCWR_Show(EMCWRPage::Alert, [Done = MoveTemp(Done)](int32 R) { if (R == 0) { MCWR_Close(); Done(); } else MCWR_ToTitle(); });
}
void MCWorldRepair_Confirm(const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Yes, const TCHAR* No, TFunction<void(bool)> Done)
{
	FMCConfirmScreen& C = GMCWR.Confirm; C.Open(GMCWR.W, GMCWR.H); C.bKeyboardNav = false; C.bInWorld = false; C.Title = Title; C.Message = Text; C.YesText = C.YesButton.Text = MCWR_Key(Yes); C.NoText = C.NoButton.Text = MCWR_Key(No); C.Callback = [](bool b) { GMCWR.Answer = b ? 1 : 0; };
	MCWR_Show(EMCWRPage::Confirm, [Done = MoveTemp(Done)](int32 R) { MCWR_Close(); Done(R == 1); });
}
void MCWorldRepair_Notice(const FMCRichText& Title, const FMCRichText& Text, const TCHAR* Ok, TFunction<void()> Done) { MCWR_ShowAlert(Title, Text, Ok, true, MoveTemp(Done)); }
static void MCWR_ShowBackup(const FMCRichText& Title, const FMCRichText& Text, TFunction<void(int32)> Done) // BackupConfirmScreen(..., promptForCacheErase false): 0 cancel, 1 with a backup, 2 without
{
	FMCBackupConfirmScreen& B = GMCWR.Backup; B.Open(GMCWR.W, GMCWR.H, Title, Text, MCWR_Key(TEXT("selectWorld.backupJoinConfirmButton")), false); B.CancelAction = [] { GMCWR.Answer = 0; }; B.ProceedAction = [](bool bBackup, bool) { GMCWR.Answer = bBackup ? 1 : 2; };
	MCWR_Show(EMCWRPage::Backup, [Done = MoveTemp(Done)](int32 R) { MCWR_Close(); Done(R); });
}
static void MCWR_ShowLink(const TCHAR* Url) // ConfirmLinkScreen.confirmLinkNow(this, uri, true)
{
	FMCConfirmLinkScreen& C = GMCWR.Link; C.Open(GMCWR.W, GMCWR.H, Url, true); C.bKeyboardNav = false; C.OnOpen = [] { GMCWR.Answer = 0; }; C.OnCopy = C.OnNo = [] { GMCWR.Answer = 1; };
	GMCWR.Under = GMCWR.Page; const TFunction<void(int32)> Back = GMCWR.OnAnswer; const FString U = Url;
	MCWR_Show(EMCWRPage::Link, [Back, U](int32 R) { if (R == 0) FPlatformProcess::LaunchURL(*U, nullptr, nullptr); MCWR_Show(GMCWR.Under, Back); });
}
static void MCWR_ShowSymlinks() // NoticeWithLinkScreen.createWorldSymlinkWarningScreen(() -> setScreen(null))
{
	FMCNoticeWithLinkScreen& N = GMCWR.Notice; N.Open(GMCWR.W, GMCWR.H, MCWR_Key(TEXT("symlink_warning.title.world")), MCRichArgs(TEXT("symlink_warning.message.world"), { MCPlainText(GMCWRSymlinks) }), GMCWRSymlinks); N.bKeyboardNav = false;
	N.OnOpen = [] { FPlatformProcess::LaunchURL(GMCWRSymlinks, nullptr, nullptr); }; N.OnBack = [] { GMCWR.Answer = 0; }; MCWR_Show(EMCWRPage::Notice, [](int32) { MCWR_ToTitle(); });
}

// The last world's server saves before it ends, and a cancelled helper finishes its chunk: the next action waits for both, as Java's join does.
static void MCWR_WhenFree(TFunction<void()> Do)
{
	if (!GMCWRJob && !MCMenu_OwnServerRunning()) { Do(); return; }
	GMCWR.Later = MoveTemp(Do); GMCWR.LaterUntil = FPlatformTime::Seconds() + 60.0;
}

// ---------------------------------------------------------------------------
// EditWorldScreen.makeBackupAndShowToast (:176-200). LevelStorageAccess.makeWorldBackup writes the zip into backups/.
// ---------------------------------------------------------------------------
static bool MCWR_BackupToast(const FString& Folder, const TArray<FString>& F)
{
	if (F[0] == TEXT("BACKUP")) { const double Size = F.Num() > 1 ? FCString::Atod(*F[1]) : 0.0; MCWR_Toast(MCToastId::WorldBackup, MCRichArgs(TEXT("selectWorld.edit.backupCreated"), { MCPlainText(Folder) }), MCWR_Num(TEXT("selectWorld.edit.backupSize"), (int64)FMath::CeilToDouble(Size / 1048576.0))); return true; }
	MCWR_Toast(MCToastId::WorldBackup, MCWR_Key(TEXT("selectWorld.edit.backupFailed")), MCPlainText(F.Num() > 1 ? F[1] : FString())); return false;
}
void MCWorldRepair_Backup(const FString& Folder, TFunction<void(bool)> Done)
{
	FMCRichText Text = MCWR_Colored(MCLang(TEXT("selectWorld.waitingForBackup.message")), GMCWRGray);
	GMCWR.Waiting = FMCGenericWaitingScreen::CreateWaitingWithoutButton(MCWR_Key(TEXT("selectWorld.waitingForBackup.title")), Text); GMCWR.Waiting.Open(GMCWR.W, GMCWR.H); MCWR_Show(EMCWRPage::Waiting);
	MCWR_WhenFree([Folder, Done = MoveTemp(Done)]
	{
		const TSharedRef<int32> Ok = MakeShared<int32>(-1);
		if (!MCWR_Run(TEXT("backup"), Folder, {}, [Folder, Ok](const TArray<FString>& F) { if (*Ok >= 0) return; if (F[0] == TEXT("BACKUP") || F[0] == TEXT("BACKUPFAILED")) *Ok = MCWR_BackupToast(Folder, F) ? 1 : 0; },
			[Folder, Ok, Done] { if (*Ok < 0) MCWR_BackupToast(Folder, { TEXT("BACKUPFAILED"), Folder }); MCWR_Close(); Done(*Ok == 1); })) { MCWR_BackupToast(Folder, { TEXT("BACKUPFAILED"), Folder }); MCWR_Close(); Done(false); }
	});
}

// ---------------------------------------------------------------------------
// OptimizeWorldScreen (:49-163)
// ---------------------------------------------------------------------------
static void MCWR_Optimize(const FString& Folder, const FString& Name, bool bErase, const TFunction<void()>& Done)
{
	FMCOptimizeWorldScreen& O = GMCWR.Optimize; O.State = FMCOptimizeWorldState(); O.State.Title = MCRichArgs(TEXT("optimizeWorld.title"), { MCPlainText(Name) }); O.State.Status = MCWR_Key(TEXT("optimizeWorld.stage.counting")); O.Open(GMCWR.W, GMCWR.H); O.OnCancel = [](bool) { GMCWR.Answer = 0; };
	MCWR_Show(EMCWRPage::Optimize, [Done](int32) { GMCWR.Later = nullptr; if (GMCWRJob) { MCWR_Send(TEXT("cancel")); GMCWRJob->Line = nullptr; GMCWRJob->Over = nullptr; } MCWR_Close(); Done(); });
	const TSharedRef<int32> End = MakeShared<int32>(0); // 1 finished, 2 the world could not be loaded, 3 not reachable, 4 not changed from Paper's layout
	const bool bStarted = MCWR_Run(TEXT("optimize"), Folder, { bErase ? TEXT("1") : TEXT("0") }, [End, Folder](const TArray<FString>& F)
	{
		if (F[0] == TEXT("BACKUP")) { MCWR_BackupToast(Folder, F); return; } if (F[0] == TEXT("CONVERTFAILED")) { *End = 4; return; } // PaperWorld.java: before the first change by Minecraft's own code
		FMCOptimizeWorldState& S = GMCWR.Optimize.State;
		if (F[0] == TEXT("OPT") && F.Num() >= 6)
		{
			S.Status = MCWR_Key(*F[1]); S.TotalChunks = FCString::Atoi(*F[2]); S.Converted = FCString::Atoi(*F[3]); S.Skipped = FCString::Atoi(*F[4]); S.TotalProgress = FCString::Atof(*F[5]); S.Dimensions.Reset();
			for (int32 i = 6; i + 1 < F.Num(); i += 2) { FMCOptimizeDimension& D = S.Dimensions.AddDefaulted_GetRef(); D.Id = F[i]; D.Progress = FCString::Atof(*F[i + 1]); }
		}
		else if (F[0] == TEXT("OPTIMIZED")) *End = 1; else if (F[0] == TEXT("NOSTEM") || F[0] == TEXT("ERROR")) *End = 2; else if (F[0] == TEXT("ACCESS") || F[0] == TEXT("SYMLINK")) *End = 3;
	}, [Folder, End, Done] { if (*End == 4) { MCWR_BackupToast(Folder, { TEXT("BACKUPFAILED"), Folder }); MCWR_Close(); Done(); return; } if (*End == 3) MCWorldRepair_AccessFailure(Folder); if (*End == 1 || *End == 3) { MCWR_Close(); Done(); } else MCWR_ToTitle(); }); // OptimizeWorldScreen.create returned null -> setScreen(null)
	if (!bStarted) { MCWorldRepair_AccessFailure(Folder); MCWR_Close(); Done(); }
}
void MCWorldRepair_Optimize(const FString& Folder, const FString& Name, bool bBackup, bool bErase, TFunction<void()> Done)
{
	if (bBackup) MCWorldRepair_Backup(Folder, [=](bool bOk) { if (bOk) MCWR_Optimize(Folder, Name, bErase, Done); else Done(); }); // stricter than Java: without the backup the player asked for the world is not touched
	else { MCWR_ShowMessage(TEXT("selectWorld.data_read")); MCWR_WhenFree([=] { MCWR_Optimize(Folder, Name, bErase, Done); }); }
}

// ---------------------------------------------------------------------------
// WorldOpenFlows.openWorld (:240-560)
// ---------------------------------------------------------------------------
struct FMCWROpen { FString Folder; TFunction<void(bool)> DoLoad; TFunction<void()> OnCancel; bool bCheckStem = false; };
static FMCWROpen GMCWROpen;
static void MCWR_OpenCancel() { MCWR_Close(); const TFunction<void()> F = GMCWROpen.OnCancel; if (F) F(); }
static void MCWR_OpenRead();

static void MCWR_OpenDiskSpace(bool bSafe) // openWorldCheckDiskSpace; the world's own resource pack (openWorldLoadBundledResourcePack) goes with the connection, Net/MCServerPacks.cpp
{
	uint64 Total = 0, Free = 0; const bool bLow = FPlatformMisc::GetDiskTotalAndFreeSpace(MCWR_Base(), Total, Free) && Free < 67108864ull; // LevelStorageAccess.checkForLowDiskSpace
	auto Go = [bSafe] { MCWR_Close(); const TFunction<void(bool)> F = GMCWROpen.DoLoad; if (F) F(bSafe); };
	if (!bLow) { Go(); return; }
	MCWorldRepair_Confirm(MCWR_Colored(MCLang(TEXT("selectWorld.warning.lowDiskSpace.title")), GMCWRRed), MCWR_Key(TEXT("selectWorld.warning.lowDiskSpace.description")), TEXT("gui.continue"), TEXT("gui.back"), [Go](bool b) { if (b) Go(); else MCWR_OpenCancel(); });
}

static void MCWR_OpenStem(bool bSafe) // openWorldLoadLevelStem, openWorldCheckWorldStemCompatibility
{
	// The server loads the same data again and reports what fails. Loading it here first is only needed where the answer can be anything but "stable":
	// with data packs of the player in the world, and after an upgrade.
	if (!GMCWROpen.bCheckStem) { MCWR_OpenDiskSpace(bSafe); return; }
	MCWR_ShowMessage(TEXT("selectWorld.resource_load")); const TSharedRef<TArray<FString>> A = MakeShared<TArray<FString>>();
	const bool bStarted = MCWR_Run(TEXT("stem"), GMCWROpen.Folder, { bSafe ? TEXT("1") : TEXT("0") }, [A](const TArray<FString>& F) { *A = F; }, [A, bSafe]
	{
		const FString What = A->Num() ? (*A)[0] : FString();
		if (What == TEXT("STEM") && A->Num() >= 3)
		{
			const bool bCustom = (*A)[1] == TEXT("1"); if (!bCustom && (*A)[2] != TEXT("1")) { MCWR_OpenDiskSpace(bSafe); return; }
			const TCHAR* Kind = bCustom ? TEXT("customized") : TEXT("experimental"); // askForBackup
			MCWR_ShowBackup(MCWR_Key(*FString::Printf(TEXT("selectWorld.backupQuestion.%s"), Kind)), MCWR_Key(*FString::Printf(TEXT("selectWorld.backupWarning.%s"), Kind)), [bSafe](int32 R)
			{
				if (R == 0) MCWR_OpenCancel(); else if (R == 1) MCWorldRepair_Backup(GMCWROpen.Folder, [bSafe](bool bOk) { if (bOk) MCWR_OpenDiskSpace(bSafe); else MCWR_OpenCancel(); }); else MCWR_OpenDiskSpace(bSafe);
			});
		}
		else if (What == TEXT("ACCESS")) { MCWorldRepair_AccessFailure(GMCWROpen.Folder); MCWR_ToTitle(); }
		else if (What == TEXT("SYMLINK")) MCWR_ShowSymlinks();
		else if (!bSafe)
		{
			MCWR_Close(); GMCMenuDatapackFailure.bInWorld = false; GMCMenuDatapackFailure.OnCancel = [] { GMCMenuDatapackFailureOpen = false; MCWR_OpenCancel(); }; GMCMenuDatapackFailure.OnSafeMode = [] { GMCMenuDatapackFailureOpen = false; MCWR_OpenStem(true); }; GMCMenuDatapackFailureOpen = true;
		}
		else MCWR_ShowAlert(MCWR_Key(TEXT("datapackFailure.safeMode.failed.title")), MCWR_Key(TEXT("datapackFailure.safeMode.failed.description")), TEXT("gui.back"), true, [] { MCWR_OpenCancel(); });
	});
	if (!bStarted) MCWR_OpenDiskSpace(bSafe); // no helper: the server's own answer decides
}

static void MCWR_OpenUpgrade(bool bFileFix) // upgradeAndOpenWorld, tryFileFixAndReportErrors
{
	GMCWROpen.bCheckStem = true; if (!bFileFix) { MCWR_OpenStem(false); return; }
	for (int32& N : GMCWR.Fix) N = 0; GMCWR.FixType.Empty(); GMCWR.bFixCancel = false;
	MCWR_Show(EMCWRPage::FileFix, [](int32) { GMCWR.bFixCancel = true; GMCWR.OnAnswer = nullptr; MCWR_Send(TEXT("cancel")); });
	const TSharedRef<TArray<FString>> A = MakeShared<TArray<FString>>();
	const bool bStarted = MCWR_Run(TEXT("filefix"), GMCWROpen.Folder, {}, [A](const TArray<FString>& F)
	{
		if (F[0] == TEXT("FIX") && F.Num() >= 7) { for (int32 i = 0; i < 6; ++i) GMCWR.Fix[i] = FCString::Atoi(*F[i + 1]); GMCWR.FixType = F.Num() > 7 ? F[7] : FString(); } else *A = F;
	}, [A]
	{
		const FString What = A->Num() ? (*A)[0] : FString(), Arg = A->Num() > 1 ? (*A)[1] : FString();
		if (What == TEXT("FIXED")) MCWorldRepair_Confirm(MCWR_Key(TEXT("upgradeWorld.done")), MCWR_Key(TEXT("upgradeWorld.joinNow")), TEXT("gui.yes"), TEXT("gui.no"), [](bool b) { if (b) MCWR_OpenStem(false); else MCWR_OpenCancel(); });
		else if (What == TEXT("CANCELED")) MCWR_ShowAlert(MCWR_Key(TEXT("upgradeWorld.canceled.title")), MCWR_Key(TEXT("upgradeWorld.canceled.message")), TEXT("gui.ok"), true, [] { MCWR_OpenCancel(); });
		else if (What == TEXT("ABORTED") && Arg == TEXT("symlink")) MCWR_ShowAlert(MCWR_Key(TEXT("upgradeWorld.symlink.title")), MCWR_Key(TEXT("upgradeWorld.symlink.message")), TEXT("gui.back"), true, [] { MCWR_OpenCancel(); });
		else if (What == TEXT("CLEANUP")) MCWR_ShowAlert(MCWR_Key(TEXT("upgradeWorld.failed_cleanup.title")), MCRichArgs(TEXT("upgradeWorld.failed_cleanup.message"), { MCWR_Colored(Arg, -8355712) }), TEXT("gui.back"), true, [] { MCWR_OpenCancel(); });
		else if (What == TEXT("ACCESS")) { MCWorldRepair_AccessFailure(GMCWROpen.Folder); MCWR_ToTitle(); }
		else
		{
			// FileFixerAbortedScreen: the rows of ConfirmScreen with "back" and "report a bug". An unexpected error crashes the game in Java; here it lands on this screen as well, the fixer has left the old files in place.
			FMCConfirmScreen& C = GMCWR.Confirm; C.Open(GMCWR.W, GMCWR.H); C.bKeyboardNav = false; C.bInWorld = false; C.Title = MCWR_Key(TEXT("upgradeWorld.aborted.title")); C.Message = MCWR_Key(Arg == TEXT("exists") ? TEXT("upgradeWorld.aborted.file_already_exists") : TEXT("upgradeWorld.aborted.message"));
			C.YesText = C.YesButton.Text = MCWR_Key(TEXT("gui.back")); C.NoText = C.NoButton.Text = MCWR_Key(TEXT("upgradeWorld.aborted.reportBug")); C.Callback = [](bool b) { GMCWR.Answer = b ? 0 : 1; };
			MCWR_Show(EMCWRPage::Aborted, [](int32 R) { if (R == 0) MCWR_OpenCancel(); else MCWR_ShowLink(GMCWRBugs); });
		}
	});
	if (!bStarted) { MCWorldRepair_AccessFailure(GMCWROpen.Folder); MCWR_ToTitle(); }
}

static void MCWR_OpenVersion(const TArray<FString>& S) // openWorldCheckVersionCompatibility; S = SUMMARY compatible backup severe key version fileFixing current
{
	const FString Version = S[5].IsEmpty() ? MCLang(TEXT("selectWorld.versionUnknown")) : S[5]; const bool bFix = S[6] == TEXT("1"); // LevelSummary.getWorldVersionName
	if (S[1] != TEXT("1")) { MCWR_ShowAlert(MCWR_Colored(MCLang(TEXT("selectWorld.incompatible.title")), -65536), MCRichArgs(TEXT("selectWorld.incompatible.description"), { MCPlainText(Version) }), TEXT("gui.back"), true, [] { MCWR_OpenCancel(); }); return; }
	if (S[2] != TEXT("1")) { MCWR_OpenUpgrade(bFix); return; }
	FMCRichText Question = MCWR_Key(*(TEXT("selectWorld.backupQuestion.") + S[4])); if (S[3] == TEXT("1")) for (FMCTextRun& T : Question) { T.bHasColor = true; T.Color = -2142128 & 0xFFFFFF; }
	MCWR_ShowBackup(Question, MCRichArgs(*(TEXT("selectWorld.backupWarning.") + S[4]), { MCPlainText(Version), MCPlainText(S[7]) }), [bFix](int32 R)
	{
		if (R == 0) MCWR_OpenCancel(); else if (R == 1) MCWorldRepair_Backup(GMCWROpen.Folder, [bFix](bool bOk) { if (bOk) MCWR_OpenUpgrade(bFix); else MCWR_OpenCancel(); }); else MCWR_OpenUpgrade(bFix);
	});
}

static void MCWR_ShowRecover();
static void MCWR_OpenRead() // openWorldLoadLevelData
{
	MCWR_ShowMessage(TEXT("selectWorld.data_read")); const TSharedRef<TArray<TArray<FString>>> A = MakeShared<TArray<TArray<FString>>>();
	const bool bStarted = MCWR_Run(TEXT("inspect"), GMCWROpen.Folder, {}, [A](const TArray<FString>& F) { A->Add(F); }, [A]
	{
		const TArray<FString> Last = A->Num() ? A->Last() : TArray<FString>(); const FString What = Last.Num() ? Last[0] : FString();
		if (What == TEXT("SUMMARY") && Last.Num() >= 8) MCWR_OpenVersion(Last);
		else if (What == TEXT("BROKEN"))
		{
			for (const TArray<FString>& F : *A) if (F[0] == TEXT("ISSUE") && F.Num() >= 5)
			{
				FMCWRFile& X = GMCWR.Files[F[1] == TEXT("1") ? 1 : 0]; X.bNone = F[2] == TEXT("none"); X.bMissing = F[2] == TEXT("missing");
				X.Time = F[4].IsEmpty() ? MCWR_Key(TEXT("recover_world.state_entry.unknown")) : MCPlainText(F[4]); for (FMCTextRun& T : X.Time) { T.bHasColor = true; T.Color = GMCWRGray; }
				X.Text = MCWR_Colored(X.bNone ? MCLang(TEXT("recover_world.issue.none")) : X.bMissing ? MCLang(TEXT("recover_world.issue.missing_file")) : F[3], X.bNone ? GMCWRGreen : GMCWRRed);
			}
			MCWR_ShowRecover();
		}
		else if (What == TEXT("SYMLINK")) MCWR_ShowSymlinks();
		else { MCWorldRepair_AccessFailure(GMCWROpen.Folder); MCWR_ToTitle(); }
	});
	if (!bStarted) { MCWorldRepair_AccessFailure(GMCWROpen.Folder); MCWR_ToTitle(); }
}

void MCWorldRepair_OpenWorld(const FString& Folder, TFunction<void(bool)> DoLoad, TFunction<void()> OnCancel)
{
	GMCWROpen.Folder = Folder; GMCWROpen.DoLoad = MoveTemp(DoLoad); GMCWROpen.OnCancel = MoveTemp(OnCancel); GMCWROpen.bCheckStem = false;
	const FString Dir = MCWR_Base() / Folder; TArray<uint8> Gz; FMCWorldListScreen::FEntry E;
	const bool bPlain = FFileHelper::LoadFileToArray(Gz, *(Dir / TEXT("level.dat")), FILEREAD_Silent) && MCWorldList_ReadLevelDat(Gz, E) && E.SavedVersion == MC264::DataVersion && E.MinecraftVersionId == 5136 && E.Series == TEXT("main"); // last saved by this very version: nothing to ask
	bool bPacks = false; FPlatformFileManager::Get().GetPlatformFile().IterateDirectory(*(Dir / TEXT("datapacks")), [&bPacks](const TCHAR*, bool) { bPacks = true; return false; });
	if (bPlain && !bPacks) { MCWR_OpenStem(false); return; }
	MCWR_ShowMessage(TEXT("selectWorld.data_read"));
	MCWR_WhenFree([bPlain] { if (bPlain) MCWR_OpenUpgrade(false); else MCWR_OpenRead(); });
}
// ---------------------------------------------------------------------------
// RecoverWorldDataScreen
// ---------------------------------------------------------------------------
struct FMCWRRecoverPos { TArray<FMCRichText> Message, Issues; int32 MessageX = 0, MessageY = 0, IssuesX = 0, IssuesY = 0, TitleX = 0, TitleY = 0; FMCButton Bug, Restore, Back; };
static FMCWRRecoverPos MCWR_RecoverPos()
{
	FMCWRRecoverPos P; const int32 Max = GMCWR.W - 50; FMCTextRun Bold; Bold.bBold = true; const FMCRichText Title = MCRichArgs(TEXT("recover_world.title"), {}, Bold);
	MCGui_Split(MCRichArgs(TEXT("recover_world.message"), { MCWR_Colored(GMCWR.Folder, GMCWRGray) }), Max, P.Message);
	FMCRichText Issues; for (int32 i = 0; i < 2; ++i) // buildInfoText: a second file that is missing has no line
	{
		const FMCWRFile& X = GMCWR.Files[i]; if (i == 1 && X.bMissing) continue; if (Issues.Num()) Issues.Append(MCPlainText(TEXT("\n")));
		Issues.Append(MCRichArgs(TEXT("recover_world.state_entry"), { X.Time })); Issues.Append(X.Text);
	}
	MCGui_Split(Issues, Max, P.Issues); int32 MW = 0, IW = 0; for (const FMCRichText& L : P.Message) MW = FMath::Max(MW, MCGui_Width(L)); for (const FMCRichText& L : P.Issues) IW = FMath::Max(IW, MCGui_Width(L));
	const int32 TW = MCGui_Width(Title), Row = 120 + 5 + 120, ColW = FMath::Max(FMath::Max(TW, Row), FMath::Max(MW, IW)), HM = P.Message.Num() * 9, HI = P.Issues.Num() * 9, H = 9 + 8 + HM + 8 + HI + 8 + 20 + 8 + 20;
	const int32 X = (int32)(0.5f * (float)(GMCWR.W - ColW)); int32 Y = (int32)(0.5f * (float)(GMCWR.H - H)); auto Mid = [&](int32 W) { return X + (int32)(0.5f * (float)(ColW - W)); };
	P.TitleX = Mid(TW); P.TitleY = Y; Y += 17; P.MessageX = Mid(MW) + MW / 2; P.MessageY = Y; Y += HM + 8; P.IssuesX = Mid(IW); P.IssuesY = Y; Y += HI + 8;
	auto Place = [&](FMCButton& B, int32 BX, int32 BY, const TCHAR* Key, int32 Id) { B.X = BX; B.Y = BY; B.W = 120; B.H = 20; B.Id = 7300 + Id; B.Text = MCWR_Key(Key); B.bKeyboard = GMCWR.bKeyboard; B.bFocused = GMCWR.bKeyboard && GMCWR.Nav.Focused == Id; };
	Place(P.Bug, Mid(Row), Y, TEXT("recover_world.bug_tracker"), 0); Place(P.Restore, Mid(Row) + 125, Y, TEXT("recover_world.restore"), 1); Place(P.Back, Mid(120), Y + 28, TEXT("gui.back"), 2);
	P.Restore.bActive = !GMCWR.Files[0].bNone && GMCWR.Files[1].bNone; if (!P.Restore.bActive) P.Restore.TooltipKey = TEXT("recover_world.no_fallback");
	return P;
}
static void MCWR_RecoverAnswer(int32 R) // 0 bug tracker, 1 restore, 2 back (also escape: onClose -> callback.accept(false))
{
	if (R == 0) { MCWR_ShowLink(GMCWRBugs); return; }
	if (R == 2) { MCWR_OpenCancel(); return; }
	MCWR_ShowMessage(TEXT("recover_world.restoring")); const TSharedRef<bool> Ok = MakeShared<bool>(false); const FString Folder = GMCWROpen.Folder;
	const TFunction<void()> Over = [Ok]
	{
		if (*Ok) MCWorldRepair_Confirm(MCWR_Key(TEXT("recover_world.done.title")), MCWR_Key(TEXT("recover_world.done.success")), TEXT("gui.continue"), TEXT("gui.back"), [](bool b) { if (b) MCWR_OpenRead(); else MCWR_OpenCancel(); });
		else MCWR_ShowAlert(MCWR_Key(TEXT("recover_world.done.title")), MCWR_Key(TEXT("recover_world.done.failed")), TEXT("gui.back"), true, [] { MCWR_OpenCancel(); });
	};
	if (!MCWR_Run(TEXT("restore"), Folder, {}, [Ok, Folder](const TArray<FString>& F) { if (F[0] == TEXT("BACKUP") || F[0] == TEXT("BACKUPFAILED")) MCWR_BackupToast(Folder, F); else if (F[0] == TEXT("RESTORED")) *Ok = F.Num() > 1 && F[1] == TEXT("1"); }, Over)) Over();
}
static void MCWR_ShowRecover() { GMCWR.Folder = GMCWROpen.Folder; MCWR_Show(EMCWRPage::Recover, [](int32 R) { MCWR_RecoverAnswer(R); }); }

// ---------------------------------------------------------------------------
// CreateWorldScreen: what WorldOpenFlows.recreateWorldData reads, and a new world the server's properties cannot describe
// ---------------------------------------------------------------------------
void MCWorldRepair_Recreate(const FString& Folder, TFunction<void(const FMCRecreateData*)> Done)
{
	MCWR_ShowMessage(TEXT("selectWorld.data_read"));
	MCWR_WhenFree([Folder, Done = MoveTemp(Done)]
	{
		const TSharedRef<FMCRecreateData> D = MakeShared<FMCRecreateData>(); const TSharedRef<int32> Ok = MakeShared<int32>(0);
		const bool bStarted = MCWR_Run(TEXT("recreate"), Folder, {}, [D, Ok](const TArray<FString>& F)
		{
			if (F[0] == TEXT("RULE") && F.Num() >= 3) D->GameRules.Add(F[1], F[2]);
			else if (F[0] == TEXT("SYMLINK")) *Ok = 2;
			else if (F[0] == TEXT("RECREATE") && F.Num() >= 14)
			{
				*Ok = 1; D->Name = F[1]; D->Seed = F[2]; D->bStructures = F[3] == TEXT("1"); D->bBonusChest = F[4] == TEXT("1"); D->bAllowCommands = F[5] == TEXT("1"); D->Difficulty = FCString::Atoi(*F[6]); D->bHardcore = F[7] == TEXT("1"); D->GameMode = F[8]; D->bOldCustomized = F[9] == TEXT("1"); D->LevelType = F[10]; D->Extra = F[11];
				F[12].ParseIntoArray(D->EnabledPacks, TEXT(",")); F[13].ParseIntoArray(D->DisabledPacks, TEXT(","));
			}
		}, [D, Ok, Done] { if (*Ok == 2) { MCWR_ShowSymlinks(); return; } MCWR_Close(); Done(*Ok == 1 ? &*D : nullptr); });
		if (!bStarted) { MCWR_Close(); Done(nullptr); }
	});
}
void MCWorldRepair_Create(const FString& Folder, const TArray<FString>& Values, TFunction<void(bool)> Done)
{
	MCWR_ShowMessage(TEXT("createWorld.preparing"));
	MCWR_WhenFree([Folder, Values, Done = MoveTemp(Done)] { const TSharedRef<bool> Ok = MakeShared<bool>(false); if (!MCWR_Run(TEXT("create"), Folder, Values, [Ok](const TArray<FString>& F) { if (F[0] == TEXT("CREATED")) *Ok = true; }, [Ok, Done] { MCWR_Close(); Done(*Ok); })) { MCWR_Close(); Done(false); } });
}

// ---------------------------------------------------------------------------
// Drawing and input
// ---------------------------------------------------------------------------
void MCGui_TitleBackground(FMCGuiList& L, int32 From) // the shared screens draw the in-world menu background; before a world is open it is the other one (Screen.extractBackground)
{
	for (int32 i = From; i < L.Ops.Num(); ++i) if (L.Ops[i].Id == TEXT("textures/gui/inworld_menu_background.png")) L.Ops[i].Id = TEXT("textures/gui/menu_background.png");
}

static FMCButton MCWR_FixCancel() { FMCButton B; B.X = (GMCWR.W - 200) / 2; B.Y = GMCWR.H / 2 + 100; B.W = 200; B.H = 20; B.Text = MCWR_Key(TEXT("gui.cancel")); B.bActive = !GMCWR.bFixCancel; B.bKeyboard = GMCWR.bKeyboard; B.bFocused = GMCWR.bKeyboard && GMCWR.Nav.Focused == 0; return B; }
static void MCWR_DrawFileFix(FMCGuiList& L, int32 Mx, int32 My, double NowMs) // FileFixerProgressScreen
{
	const int32 W = GMCWR.W, H = GMCWR.H, Top = H / 2 - 50, Color = -6250336; const int32* N = GMCWR.Fix; L.MenuBackground(W, H, false); L.Centered(MCWR_Key(TEXT("upgradeWorld.title")), W / 2, Top, -1);
	auto Progress = [](int32 Done, int32 All) { return All == 0 ? 0.0f : FMath::Clamp((float)Done / (float)All, 0.0f, 1.0f); };
	auto Bar = [&](int32 Y, float P) { const int32 X = (W - 200) / 2; L.Fill(X, Y, X + 200, Y + 2, -16777216); L.Fill(X, Y, X + FMath::RoundToInt32(P * 200.0f), Y + 2, -16711936); };
	int32 Y = Top;
	if (N[1] > 0)
	{
		Y += 12; Bar(Y, Progress(N[4], N[5])); Y += 7; L.Centered(MCWR_Num(TEXT("upgradeWorld.info.converted"), N[0]), W / 2, Y, Color); L.Centered(MCWR_Num(TEXT("upgradeWorld.info.total"), N[1]), W / 2, Y + 12, Color);
		Y += 24; L.Centered(MCRichArgs(TEXT("upgradeWorld.info.file_fix_stage"), { MCPlainText(FString::FromInt(N[4])), MCPlainText(FString::FromInt(N[5])) }), W / 2, Y, Color);
		if (!GMCWR.FixType.IsEmpty())
		{
			const float P = Progress(N[2], N[3]); Y += 34; L.Centered(MCWR_Key(*(TEXT("upgradeWorld.progress.type.") + GMCWR.FixType)), W / 2, Y, Color);
			Y += 12; Bar(Y, P); Y += 7; L.Centered(MCWR_Num(TEXT("upgradeWorld.progress.percentage"), FMath::FloorToInt32(P * 100.0f)), W / 2, Y, Color);
		}
	}
	else L.Centered(MCWR_Key(TEXT("upgradeWorld.info.scanning")), W / 2, Y + 12, Color);
	MCWR_FixCancel().Draw(L, Mx, My, NowMs);
}

void MCWorldRepair_Draw(FMCGuiList& L, int32 GuiW, int32 GuiH, int32 Mx, int32 My, double NowMs)
{
	FMCWRState& S = GMCWR; S.W = GuiW; S.H = GuiH; const int32 From = L.Ops.Num();
	S.Alert.GuiW = S.Confirm.GuiW = S.Backup.GuiW = S.Link.GuiW = S.Notice.GuiW = S.Waiting.GuiW = S.Optimize.GuiW = GuiW; S.Alert.GuiH = S.Confirm.GuiH = S.Backup.GuiH = S.Link.GuiH = S.Notice.GuiH = S.Waiting.GuiH = S.Optimize.GuiH = GuiH;
	switch (S.Page)
	{
	case EMCWRPage::Message: L.MenuBackground(GuiW, GuiH, false); S.Message.Draw(L, GuiW, GuiH); break;
	case EMCWRPage::Waiting: S.Waiting.Draw(L, Mx, My, NowMs); break;
	case EMCWRPage::Optimize: S.Optimize.Draw(L, Mx, My, NowMs); break;
	case EMCWRPage::FileFix: MCWR_DrawFileFix(L, Mx, My, NowMs); break;
	case EMCWRPage::Aborted: case EMCWRPage::Confirm: S.Confirm.Draw(L, Mx, My, NowMs); break;
	case EMCWRPage::Alert: S.Alert.Draw(L, Mx, My, NowMs); break;
	case EMCWRPage::Backup: S.Backup.Draw(L, Mx, My, NowMs); break;
	case EMCWRPage::Link: S.Link.Draw(L, Mx, My, NowMs); break;
	case EMCWRPage::Notice: S.Notice.Draw(L, Mx, My, NowMs); break;
	case EMCWRPage::Recover:
	{
		const FMCWRRecoverPos P = MCWR_RecoverPos(); L.MenuBackground(GuiW, GuiH, false); FMCTextRun Bold; Bold.bBold = true; L.String(MCRichArgs(TEXT("recover_world.title"), {}, Bold), P.TitleX, P.TitleY, -1);
		int32 Y = P.MessageY; for (const FMCRichText& T : P.Message) { L.Centered(T, P.MessageX, Y, -1); Y += 9; } Y = P.IssuesY; for (const FMCRichText& T : P.Issues) { L.String(T, P.IssuesX, Y, -1); Y += 9; }
		P.Bug.Draw(L, Mx, My, NowMs); P.Restore.Draw(L, Mx, My, NowMs); P.Back.Draw(L, Mx, My, NowMs); if (!P.Restore.TooltipKey.IsEmpty()) MCWidgetTooltip(L, P.Restore, Mx, My, NowMs, GuiW, GuiH);
		break;
	}
	default: break;
	}
	MCGui_TitleBackground(L, From);
}

static void MCWR_Dispatch() { if (GMCWR.Answer == INDEX_NONE) return; const int32 A = GMCWR.Answer; GMCWR.Answer = INDEX_NONE; const TFunction<void(int32)> F = GMCWR.OnAnswer; if (F) F(A); }

bool MCWorldRepair_Click(int32 Mx, int32 My)
{
	FMCWRState& S = GMCWR; if (S.Page == EMCWRPage::None) return false;
	const bool bErase = S.Backup.bEraseSelected; bool bHit = false; S.bKeyboard = false;
	switch (S.Page)
	{
	case EMCWRPage::Optimize: bHit = S.Optimize.Click(Mx, My); break;
	case EMCWRPage::FileFix: if (MCWR_FixCancel().Hit(Mx, My)) { bHit = true; S.Answer = 0; } break;
	case EMCWRPage::Aborted: case EMCWRPage::Confirm: bHit = S.Confirm.Click(Mx, My); break;
	case EMCWRPage::Alert: bHit = S.Alert.Click(Mx, My); break;
	case EMCWRPage::Backup: bHit = S.Backup.Click(Mx, My) || bErase != S.Backup.bEraseSelected; break;
	case EMCWRPage::Link: bHit = S.Link.Click(Mx, My); break;
	case EMCWRPage::Notice: bHit = S.Notice.Click(Mx, My); break;
	case EMCWRPage::Recover: { const FMCWRRecoverPos P = MCWR_RecoverPos(); if (P.Bug.Hit(Mx, My)) S.Answer = 0; else if (P.Restore.Hit(Mx, My)) S.Answer = 1; else if (P.Back.Hit(Mx, My)) S.Answer = 2; bHit = S.Answer != INDEX_NONE; break; }
	default: break;
	}
	if (bHit) MCUi_Click(); // AbstractWidget.playDownSound
	MCWR_Dispatch(); return true;
}

static void MCWR_NavKey(int32 Vk, bool bShift) // the two screens drawn here: Tab, arrows and selection (Screen.keyPressed)
{
	FMCWRState& S = GMCWR; S.Nav.ScreenW = S.W; S.Nav.ScreenH = S.H; S.Nav.Items.Reset(); S.bKeyboard = true;
	auto Add = [&S](const FMCButton& B, int32 Id) { S.Nav.Items.Add({ B.X, B.Y, B.W, B.H, B.bActive, Id }); };
	if (S.Page == EMCWRPage::FileFix) Add(MCWR_FixCancel(), 0); else { const FMCWRRecoverPos P = MCWR_RecoverPos(); Add(P.Bug, 0); Add(P.Restore, 1); Add(P.Back, 2); }
	if (Vk == 9) S.Nav.Tab(!bShift); else if (Vk >= 1073741903 && Vk <= 1073741906) S.Nav.Arrow(3 - (Vk - 1073741903));
	else if (Vk == 40 || Vk == 44 || Vk == 88) { const int32 I = S.Nav.PressSelection(); if (I >= 0) { MCSoundManager::PlayUi(); S.Answer = I; } }
}
void MCWorldRepair_Key(int32 Vk, bool bShift, bool bCtrl)
{
	FMCWRState& S = GMCWR; const bool bSelect = Vk == 40 || Vk == 44 || Vk == 88; bool bHit = false;
	switch (S.Page)
	{
	case EMCWRPage::Aborted: if (Vk == 41) S.Answer = 0; else bHit = S.Confirm.Key(Vk, bShift); break; // onClose -> the same runnable as the back button
	case EMCWRPage::Confirm: bHit = S.Confirm.Key(Vk, bShift); break;
	case EMCWRPage::Alert: bHit = S.Alert.Key(Vk, bShift); break;
	case EMCWRPage::Backup: bHit = S.Backup.Key(Vk, bShift, bCtrl); break;
	case EMCWRPage::Link: bHit = S.Link.Key(Vk, bShift); break;
	case EMCWRPage::Notice: bHit = S.Notice.Key(Vk, bShift); break;
	case EMCWRPage::Recover: if (Vk == 41) S.Answer = 2; else MCWR_NavKey(Vk, bShift); break;
	case EMCWRPage::FileFix: if (Vk != 41) MCWR_NavKey(Vk, bShift); break; // shouldCloseOnEsc false
	case EMCWRPage::Optimize: if (bSelect || Vk == 9) { if (Vk == 9) S.Optimize.CancelButton.bFocused = S.Optimize.CancelButton.bKeyboard = true; else if (S.Optimize.CancelButton.bFocused) { bHit = true; S.Answer = 0; } } break;
	default: break;
	}
	if (bHit && bSelect) MCSoundManager::PlayUi();
	MCWR_Dispatch();
}

void MCWorldRepair_Tick()
{
	MCWR_TickJob();
	if (!GMCWR.Later) return;
	if (!GMCWRJob && !MCMenu_OwnServerRunning()) { const TFunction<void()> F = MoveTemp(GMCWR.Later); GMCWR.Later = nullptr; F(); }
	else if (FPlatformTime::Seconds() > GMCWR.LaterUntil) { GMCWR.Later = nullptr; UE_LOG(LogMCUnreal, Warning, TEXT("WORLD TOOL: the world is still in use")); MCWR_ToTitle(); }
}

#if !UE_BUILD_SHIPPING
// mc.test.worldscreen <page>: the screens with made up numbers, no world is touched.
static FAutoConsoleCommand GMCTestWorldScreen(TEXT("mc.test.worldscreen"), TEXT("mc.test.worldscreen <message|waiting|optimize|filefix|aborted|recover|recover2|alert|confirm|backup|link|symlink|toast|close> - show a world repair screen."), FConsoleCommandWithArgsDelegate::CreateStatic([](const TArray<FString>& Args)
{
	const FString P = Args.Num() ? Args[0] : FString(); GMCWROpen = FMCWROpen(); GMCWROpen.Folder = TEXT("Test World");
	if (P == TEXT("message")) MCWR_ShowMessage(TEXT("selectWorld.data_read"));
	else if (P == TEXT("waiting")) { GMCWR.Waiting = FMCGenericWaitingScreen::CreateWaitingWithoutButton(MCWR_Key(TEXT("selectWorld.waitingForBackup.title")), MCWR_Colored(MCLang(TEXT("selectWorld.waitingForBackup.message")), GMCWRGray)); MCWR_Show(EMCWRPage::Waiting); }
	else if (P == TEXT("optimize"))
	{
		FMCOptimizeWorldScreen& O = GMCWR.Optimize; O.Open(GMCWR.W, GMCWR.H); O.OnCancel = [](bool) { GMCWR.Answer = 0; }; O.State = FMCOptimizeWorldState(); O.State.Title = MCRichArgs(TEXT("optimizeWorld.title"), { MCPlainText(TEXT("Test World")) }); O.State.Status = MCWR_Key(TEXT("optimizeWorld.stage.upgrading.chunks"));
		O.State.TotalChunks = 1000; O.State.Converted = 420; O.State.Skipped = 80; O.State.TotalProgress = 0.5f; O.State.Dimensions = { { TEXT("minecraft:overworld"), 0.3f }, { TEXT("minecraft:the_nether"), 0.15f }, { TEXT("minecraft:the_end"), 0.05f } }; MCWR_Show(EMCWRPage::Optimize, [](int32) { MCWR_Close(); });
	}
	else if (P == TEXT("filefix")) { const int32 N[6] = { 13, 37, 5, 10, 3, 8 }; for (int32 i = 0; i < 6; ++i) GMCWR.Fix[i] = N[i]; GMCWR.FixType = TEXT("regions"); GMCWR.bFixCancel = false; MCWR_Show(EMCWRPage::FileFix, [](int32) { MCWR_Close(); }); }
	else if (P == TEXT("aborted"))
	{
		FMCConfirmScreen& C = GMCWR.Confirm; C.Open(GMCWR.W, GMCWR.H); C.bInWorld = false; C.Title = MCWR_Key(TEXT("upgradeWorld.aborted.title")); C.Message = MCWR_Key(TEXT("upgradeWorld.aborted.message")); C.YesText = MCWR_Key(TEXT("gui.back")); C.NoText = MCWR_Key(TEXT("upgradeWorld.aborted.reportBug")); C.Callback = [](bool b) { GMCWR.Answer = b ? 0 : 1; }; MCWR_Show(EMCWRPage::Aborted, [](int32 R) { if (R == 0) MCWR_Close(); else MCWR_ShowLink(GMCWRBugs); });
	}
	else if (P == TEXT("recover") || P == TEXT("recover2"))
	{
		GMCWR.Folder = TEXT("Test World"); GMCWR.Files[0] = { MCWR_Colored(TEXT("12/24/26, 10:13 PM"), GMCWRGray), MCWR_Colored(TEXT("java.util.zip.ZipException: Not in GZIP format"), GMCWRRed), false, false };
		GMCWR.Files[1] = { MCWR_Colored(TEXT("12/24/26, 10:10 PM"), GMCWRGray), MCWR_Colored(MCLang(TEXT("recover_world.issue.none")), GMCWRGreen), P == TEXT("recover"), P == TEXT("recover2") }; MCWR_Show(EMCWRPage::Recover, [](int32 R) { if (R == 0) MCWR_ShowLink(GMCWRBugs); else MCWR_Close(); });
	}
	else if (P == TEXT("alert")) MCWR_ShowAlert(MCWR_Key(TEXT("upgradeWorld.canceled.title")), MCWR_Key(TEXT("upgradeWorld.canceled.message")), TEXT("gui.ok"), true, [] {});
	else if (P == TEXT("confirm")) MCWorldRepair_Confirm(MCWR_Key(TEXT("upgradeWorld.done")), MCWR_Key(TEXT("upgradeWorld.joinNow")), TEXT("gui.yes"), TEXT("gui.no"), [](bool) {});
	else if (P == TEXT("backup")) MCWR_ShowBackup(MCWR_Key(TEXT("selectWorld.backupQuestion.file_fixing_required")), MCWR_Key(TEXT("selectWorld.backupWarning.file_fixing_required")), [](int32) {});
	else if (P == TEXT("link")) { MCWR_Show(EMCWRPage::None); MCWR_ShowLink(GMCWRBugs); }
	else if (P == TEXT("symlink")) MCWR_ShowSymlinks();
	else if (P == TEXT("toast")) MCWR_BackupToast(TEXT("Test World"), { TEXT("BACKUP"), TEXT("5000000") });
	else MCWR_Close();
	UE_LOG(LogMCUnreal, Log, TEXT("mc.test.worldscreen %s"), *P);
}));
#endif
