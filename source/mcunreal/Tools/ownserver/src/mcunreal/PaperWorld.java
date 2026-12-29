package mcunreal;

import java.io.IOException;
import java.io.UncheckedIOException;
import java.nio.channels.*;
import java.nio.file.*;
import java.nio.file.attribute.BasicFileAttributes;
import java.time.ZonedDateTime;
import java.util.*;
import java.util.stream.Stream;
import java.util.zip.*;
import net.minecraft.core.UUIDUtil;
import net.minecraft.nbt.*;
import net.minecraft.util.*;
import net.minecraft.world.level.storage.FileNameDateFormatter;

/**
 * Brings a world that a Paper server has kept into the layout of Minecraft's own server. Paper stores for every dimension what Minecraft stores once for the world:
 * dimensions/&lt;id&gt;/data/minecraft/{world_gen_settings, game_rules, weather, world_clocks, scheduled_events, wandering_trader}.dat, and difficulty, spawn and time in
 * dimensions/&lt;id&gt;/data/paper/level_overrides.dat (io.papermc.paper.world.migration.VanillaWorldMigration does the way there, this class the way back). Chunks, entities, players, maps and
 * scoreboards lie in the same places. The overworld's values are the world's; the End's clock comes from the End.
 *
 * Order: full zip into backups/, a copy beside the world, the change in the copy, a check of the copy, then the two folders change places. Until then nothing is written into the world.
 */
final class PaperWorld {
	static final class Failed extends Exception { Failed(String message, Throwable cause) { super(message, cause); } }
	record Result(String backup, long backupSize) { }

	private static final String[] SHARED = { "world_gen_settings", "game_rules", "weather", "world_clocks", "scheduled_events", "wandering_trader" };
	private static final String COPIES = "backups/.converting", ORIGINALS = "backups/.original";
	private static final String OVERWORLD = "dimensions/minecraft/overworld", OVERRIDES = "data/paper/level_overrides.dat";

	static boolean isPaper(Path world) { return Files.isRegularFile(world.resolve(OVERWORLD).resolve(OVERRIDES)) || Files.isRegularFile(world.resolve(OVERWORLD).resolve("data/minecraft/world_gen_settings.dat")); }

	/** Null: nothing to do. The world must not be open anywhere. */
	static Result convertIfNeeded(Path base, String folder, UUID owner) throws Failed {
		Path world = base.resolve(folder), copy = base.resolve(COPIES).resolve(folder), old = base.resolve(ORIGINALS).resolve(folder); // below backups/, so that no world list shows them; the same drive, so that they can change places at once
		try { recover(base); } catch (IOException e) { throw new Failed(e.toString(), e); }
		if (!isPaper(world)) return null;
		try {
			long size = size(world), free = Files.getFileStore(world).getUsableSpace(); if (free < size * 2 + 67108864L) throw new IOException("not enough disk space: " + (size * 2 / 1048576 + 64) + " MB are needed");
			Path zip;
			try (FileChannel lock = FileChannel.open(world.resolve("session.lock"), StandardOpenOption.CREATE, StandardOpenOption.WRITE); FileLock held = lock.tryLock()) {
				if (held == null) throw new IOException("the world is open in another program");
				zip = backup(base, folder);
				delete(copy); copyTree(world, copy);
				convert(copy, owner); check(world, copy);
			}
			Files.createDirectories(old.getParent());
			move(world, old);
			try { move(copy, world); } catch (IOException e) { move(old, world); throw e; }
			delete(old); // the zip has all of it
			return new Result(zip.getFileName().toString(), Files.size(zip));
		} catch (Exception e) {
			try { if (Files.isDirectory(world)) delete(copy); } catch (IOException ignored) { }
			throw new Failed(e.getMessage() == null ? e.toString() : e.getMessage(), e);
		}
	}

	/** The computer went off while the two folders changed places: the world comes back; after that moment only the old folder is left to remove. */
	private static void recover(Path base) throws IOException {
		Path originals = base.resolve(ORIGINALS); if (!Files.isDirectory(originals)) return;
		List<Path> left; try (Stream<Path> s = Files.list(originals)) { left = s.toList(); }
		for (Path old : left) { Path world = base.resolve(old.getFileName().toString()); if (!Files.exists(world)) move(old, world); else if (Files.isRegularFile(world.resolve("level.dat")) && !isPaper(world)) delete(old); }
	}

	private static long size(Path dir) throws IOException { try (Stream<Path> s = Files.walk(dir)) { long n = 0; for (Path p : (Iterable<Path>) s.filter(Files::isRegularFile)::iterator) n += Files.size(p); return n; } }

	// ------------------------------------------------------------------ the change itself; also used by WorldTool on a copy of the small files

	static void convert(Path world, UUID owner) throws IOException {
		Path over = world.resolve(OVERWORLD), root = world.resolve("data/minecraft");
		CompoundTag level = read(world.resolve("level.dat")), data = level.getCompoundOrEmpty("Data");
		if (data.isEmpty()) throw new IOException("level.dat holds no world");
		// the dimension the players start in: only the root file knows it, its place is that dimension's own
		String spawnIn = data.getString("paperSpawnDimension").orElse(data.getCompoundOrEmpty("spawn").getString("dimension").orElse("minecraft:overworld"));
		CompoundTag own = overrides(over), spawnOwn = overrides(dimension(world, spawnIn));
		if (own != null) { // not its game_type: /defaultgamemode changes the root file's only
			for (String[] k : new String[][] { { "difficulty_settings", "difficulty_settings" }, { "game_time", "Time" }, { "initialized", "initialized" } }) if (own.contains(k[0])) data.put(k[1], own.get(k[0]).copy());
		}
		if (spawnOwn != null && spawnOwn.contains("spawn")) { CompoundTag spawn = spawnOwn.getCompoundOrEmpty("spawn").copy(); spawn.putString("dimension", spawnIn); data.put("spawn", spawn); }
		if (data.getCompoundOrEmpty("DataPacks").get("Enabled") instanceof ListTag packs) packs.removeIf(t -> t.asString().orElse("").equals("paper")); // Paper's own pack
		for (String k : new String[] { "Bukkit.Version", "paperSpawnDimension", "BukkitValues" }) data.remove(k);
		String name = line(world.resolve("mcunreal_name.txt")), commands = line(world.resolve("mcunreal_allow_commands.txt")); // what the client kept beside a server that names worlds after their folder
		if (!name.isEmpty()) data.putString("LevelName", name);
		if (!commands.isEmpty()) data.putBoolean("allowCommands", commands.equals("1"));
		if (!data.contains("singleplayer_uuid")) { UUID who = ownerOf(world, owner); if (who != null) data.store("singleplayer_uuid", UUIDUtil.CODEC, who); } // Java loads its owner by this id, whatever he is called now
		Files.createDirectories(root);
		for (String s : SHARED) { Path from = over.resolve("data/minecraft/" + s + ".dat"); if (Files.isRegularFile(from)) Files.copy(from, root.resolve(s + ".dat"), StandardCopyOption.REPLACE_EXISTING); }
		endClock(world, root);
		write(level, world.resolve("level.dat"));
		// every dimension's own copies are out of use now; left there, Paper would take them for the newer ones if it ever opened the world again
		List<Path> dims; try (Stream<Path> s = Files.walk(world.resolve("dimensions"))) { dims = s.filter(p -> p.endsWith("data") && Files.isDirectory(p)).toList(); }
		for (Path d : dims) { for (String s : SHARED) Files.deleteIfExists(d.resolve("minecraft/" + s + ".dat")); Files.deleteIfExists(d.resolve("paper/level_overrides.dat")); }
	}

	private static void endClock(Path world, Path root) throws IOException {
		Path end = world.resolve("dimensions/minecraft/the_end/data/minecraft/world_clocks.dat"), all = root.resolve("world_clocks.dat"); if (!Files.isRegularFile(end) || !Files.isRegularFile(all)) return;
		CompoundTag clocks = read(all), from = read(end).getCompoundOrEmpty("data"); if (!from.contains("minecraft:the_end")) return;
		clocks.getCompoundOrEmpty("data").put("minecraft:the_end", from.get("minecraft:the_end").copy()); write(clocks, all);
	}

	private static UUID ownerOf(Path world, UUID owner) throws IOException { // the owner's own file; else the only player there is
		Path players = world.resolve("players/data"); if (!Files.isDirectory(players)) return null;
		if (Files.isRegularFile(players.resolve(owner + ".dat"))) return owner;
		List<UUID> found = new ArrayList<>();
		try (Stream<Path> s = Files.list(players)) { for (Path p : (Iterable<Path>) s::iterator) { String n = p.getFileName().toString(); if (n.endsWith(".dat") && n.length() == 40) try { found.add(UUID.fromString(n.substring(0, 36))); } catch (IllegalArgumentException ignored) { } } }
		return found.size() == 1 ? found.getFirst() : null;
	}

	private static Path dimension(Path world, String id) { int at = id.indexOf(':'); return world.resolve("dimensions").resolve(at < 0 ? "minecraft" : id.substring(0, at)).resolve(id.substring(at + 1)); }

	private static CompoundTag overrides(Path dimension) throws IOException { Path f = dimension.resolve(OVERRIDES); return Files.isRegularFile(f) ? read(f).getCompoundOrEmpty("data") : null; }

	/** Reads the finished copy back: the shared files are the overworld's, no file is missing and no other one has changed its size. */
	private static void check(Path world, Path copy) throws IOException {
		Path over = world.resolve(OVERWORLD + "/data/minecraft");
		for (String s : SHARED) {
			Path from = over.resolve(s + ".dat"), to = copy.resolve("data/minecraft/" + s + ".dat"); if (!Files.isRegularFile(from)) continue;
			CompoundTag a = read(from), b = read(to); if (s.equals("world_clocks")) { a.getCompoundOrEmpty("data").remove("minecraft:the_end"); b.getCompoundOrEmpty("data").remove("minecraft:the_end"); }
			if (!a.equals(b)) throw new IOException("the copy of " + s + " differs");
		}
		if (!read(copy.resolve("data/minecraft/world_gen_settings.dat")).getCompoundOrEmpty("data").contains("seed")) throw new IOException("no seed in the copy");
		if (read(copy.resolve("level.dat")).getCompoundOrEmpty("Data").isEmpty()) throw new IOException("no level data in the copy");
		try (Stream<Path> s = Files.walk(world)) {
			for (Path p : (Iterable<Path>) s.filter(Files::isRegularFile)::iterator) {
				String r = world.relativize(p).toString().replace('\\', '/'); if (r.equals("session.lock") || r.equals("level.dat") || r.startsWith("data/minecraft/") || r.endsWith("/level_overrides.dat") || shared(r)) continue;
				Path q = copy.resolve(r); if (!Files.isRegularFile(q) || Files.size(q) != Files.size(p)) throw new IOException("not copied: " + r);
			}
		}
	}

	private static boolean shared(String r) { for (String s : SHARED) if (r.startsWith("dimensions/") && r.endsWith("/data/minecraft/" + s + ".dat")) return true; return false; }

	// ------------------------------------------------------------------ files

	private static CompoundTag read(Path file) throws IOException { return NbtIo.readCompressed(file, NbtAccounter.unlimitedHeap()); }

	private static void write(CompoundTag tag, Path file) throws IOException { Path half = file.resolveSibling(file.getFileName() + ".part"); NbtIo.writeCompressed(tag, half); Files.move(half, file, StandardCopyOption.REPLACE_EXISTING); }

	private static String line(Path file) throws IOException { return Files.isRegularFile(file) ? new String(Files.readAllBytes(file), charset(file)).replace("\uFEFF", "").strip() : ""; }

	private static java.nio.charset.Charset charset(Path file) throws IOException { byte[] b = Files.readAllBytes(file); return b.length > 1 && (b[0] == -1 && b[1] == -2) ? java.nio.charset.StandardCharsets.UTF_16LE : java.nio.charset.StandardCharsets.UTF_8; } // Unreal writes UTF-16 when a letter is not plain ASCII

	/** LevelStorageAccess.makeWorldBackup, under a lock that is already held. */
	private static Path backup(Path base, String folder) throws IOException {
		Path dir = base.resolve("backups"), world = base.resolve(folder); Files.createDirectories(dir);
		Path zip = dir.resolve(FileUtil.findAvailableName(dir, FileNameDateFormatter.FORMATTER.format(ZonedDateTime.now()) + "_" + folder, ".zip"));
		try {
			try (ZipOutputStream out = new ZipOutputStream(new java.io.BufferedOutputStream(Files.newOutputStream(zip))); Stream<Path> s = Files.walk(world)) {
				for (Path p : (Iterable<Path>) s.filter(Files::isRegularFile)::iterator) {
					if (p.endsWith("session.lock")) continue;
					out.putNextEntry(new ZipEntry(folder + "/" + world.relativize(p).toString().replace('\\', '/'))); Files.copy(p, out); out.closeEntry();
				}
			} catch (UncheckedIOException e) { throw e.getCause(); }
			try (ZipFile z = new ZipFile(zip.toFile())) { if (z.getEntry(folder + "/level.dat") == null) throw new IOException("the backup is not complete"); }
			return zip;
		} catch (IOException e) { Files.deleteIfExists(zip); throw new IOException("no backup: " + e.getMessage(), e); }
	}

	private static void copyTree(Path from, Path to) throws IOException {
		Files.walkFileTree(from, new SimpleFileVisitor<>() {
			@Override public FileVisitResult preVisitDirectory(Path d, BasicFileAttributes a) throws IOException { Files.createDirectories(to.resolve(from.relativize(d).toString())); return FileVisitResult.CONTINUE; }
			@Override public FileVisitResult visitFile(Path f, BasicFileAttributes a) throws IOException { if (!f.endsWith("session.lock")) Files.copy(f, to.resolve(from.relativize(f).toString()), StandardCopyOption.COPY_ATTRIBUTES); return FileVisitResult.CONTINUE; }
		});
	}

	private static void move(Path from, Path to) throws IOException { // a virus scanner may hold a file for a moment
		for (int i = 0;; i++) try { Files.move(from, to); return; } catch (IOException e) { if (i >= 20) throw e; try { Thread.sleep(250); } catch (InterruptedException x) { throw e; } }
	}

	private static void delete(Path dir) throws IOException { if (!Files.exists(dir)) return; try (Stream<Path> s = Files.walk(dir)) { for (Path p : (Iterable<Path>) s.sorted(Comparator.reverseOrder())::iterator) Files.deleteIfExists(p); } }
}
