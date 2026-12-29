package mcunreal;

import java.io.*;
import java.lang.reflect.Field;
import java.util.*;
import java.util.function.BiConsumer;
import net.minecraft.core.BlockPos;
import net.minecraft.server.MinecraftServer;
import net.minecraft.server.level.*;
import net.minecraft.util.debug.ServerDebugSubscribers;
import net.minecraft.util.debugchart.*;
import net.minecraft.world.entity.*;
import net.minecraft.world.level.ChunkPos;
import net.minecraft.world.level.chunk.*;
import net.minecraft.world.level.chunk.status.ChunkStatus;
import net.minecraft.world.level.levelgen.*;
import net.minecraft.world.level.levelgen.densityfunction.SamplerContext;
import org.bukkit.Bukkit;
import org.bukkit.craftbukkit.entity.CraftPlayer;
import org.bukkit.plugin.java.JavaPlugin;

/**
 * The values Java's F3 screen reads straight from its built-in server (DebugEntryTps, ChunkSourceStats, SpawnCounts, ChunkGeneration, Heightmap, LocalDifficulty,
 * ChunkLoadStatus). The game starts its own local server with this jar (--add-plugin) and asks for them over a plugin channel while F3 is open. It changes nothing
 * in the world and writes no files.
 */
public final class DebugPlugin extends JavaPlugin {
	private static final String CHANNEL = "mcunreal:debug";
	private static final List<ChunkStatus> STATUSES = Arrays.asList(ChunkStatus.EMPTY, ChunkStatus.STRUCTURE_STARTS, ChunkStatus.STRUCTURE_REFERENCES, ChunkStatus.NOISE_BIOMES, ChunkStatus.BIOMES, ChunkStatus.TERRAIN,
		ChunkStatus.FEATURES, ChunkStatus.INITIALIZE_LIGHT, ChunkStatus.LIGHT, ChunkStatus.SPAWN, ChunkStatus.FULL); // LevelLoadingScreen.COLORS
	private boolean failed;

	@Override
	public void onEnable() {
		getServer().getMessenger().registerOutgoingPluginChannel(this, CHANNEL);
		try { openTickChart(); } catch (Throwable t) { getLogger().warning("tick chart only with cheats: " + t); }
		getServer().getScheduler().runTaskTimer(this, () -> {
			for (org.bukkit.entity.Player p : Bukkit.getOnlinePlayers()) if (!failed && p.getListeningPluginChannels().contains(CHANNEL)) {
				try { p.sendPluginMessage(this, CHANNEL, sample(((CraftPlayer) p).getHandle())); }
				catch (Throwable t) { failed = true; getLogger().log(java.util.logging.Level.WARNING, "F3 values stopped", t); }
			}
		}, 5L, 5L);
	}

	/** F3+2: the built-in server always gives its owner the tick times (IntegratedServer), a dedicated one only operators. Here whoever has the F3 values open gets them too. */
	private static void openTickChart() throws ReflectiveOperationException {
		MinecraftServer server = MinecraftServer.getServer(); ServerDebugSubscribers own = new ServerDebugSubscribers(server) {
			@Override public boolean hasRequiredPermissions(ServerPlayer player) { return super.hasRequiredPermissions(player) || player.getBukkitEntity().getListeningPluginChannels().contains(CHANNEL); }
		};
		Field subscribers = MinecraftServer.class.getDeclaredField("debugSubscribers"); subscribers.setAccessible(true); subscribers.set(server, own);
		Field logger = net.minecraft.server.dedicated.DedicatedServer.class.getDeclaredField("tickTimeLogger"); logger.setAccessible(true); logger.set(server, new RemoteSampleLogger(TpsDebugDimensions.values().length, own, RemoteDebugSampleType.TICK_TIME));
	}

	private static byte[] sample(ServerPlayer player) throws IOException {
		ByteArrayOutputStream bytes = new ByteArrayOutputStream(4096); DataOutputStream o = new DataOutputStream(bytes); ServerLevel level = player.level(); MinecraftServer server = level.getServer(); ServerChunkCache source = level.getChunkSource(); BlockPos feet = player.blockPosition();
		o.writeByte(1); o.writeFloat(server.getCurrentSmoothedTickTime()); o.writeBoolean(server.tickRateManager().isSprinting());
		o.writeInt(source.getLoadedChunksCount()); o.writeUTF(entities(level));
		NaturalSpawner_write(o, source);
		LevelChunk chunk = source.getChunkNow(feet.getX() >> 4, feet.getZ() >> 4); List<String[]> facts = new ArrayList<>(); BiConsumer<String, String> add = (k, v) -> facts.add(new String[] { k, v });
		SamplerContext context = SamplerContext.builder().enableCaches().build(); ChunkGenerator generator = source.getGenerator(); RandomState random = source.randomState();
		generator.addDebugScreenInfo(add, random, feet, context); generator.getBiomeSource().addDebugInfo(add, feet, random.createClimateSampler(context)); if (chunk != null && chunk.isOldNoiseGeneration()) add.accept("Blending", "Old");
		o.writeByte(facts.size()); for (String[] f : facts) { o.writeUTF(f[0]); o.writeUTF(f[1]); }
		o.writeBoolean(chunk != null); if (chunk != null) { o.writeLong(chunk.getInhabitedTime()); for (Heightmap.Types t : Heightmap.Types.values()) o.writeInt(chunk.getHeight(t, feet.getX(), feet.getZ())); }
		int radius = 16 + ChunkLevel.RADIUS_AROUND_FULL_CHUNK; o.writeByte(radius); for (int x = -radius; x <= radius; x++) for (int z = -radius; z <= radius; z++) o.writeByte(STATUSES.indexOf(source.chunkMap.getLatestStatus(ChunkPos.pack((feet.getX() >> 4) + x, (feet.getZ() >> 4) + z))));
		return bytes.toByteArray();
	}

	private static void NaturalSpawner_write(DataOutputStream o, ServerChunkCache source) throws IOException {
		net.minecraft.world.level.NaturalSpawner.SpawnState s = source.getLastSpawnState(); o.writeBoolean(s != null); if (s == null) return;
		o.writeInt(s.getSpawnableChunkCount()); MobCategory[] all = MobCategory.values(); o.writeByte(all.length); for (MobCategory c : all) { o.writeUTF(c.getDebugName()); o.writeInt(s.getMobCategoryCounts().getInt(c)); }
	}

	private static String entities(ServerLevel level) { // PersistentEntitySectionManager.gatherStats; Paper keeps its entities elsewhere, so the same counts are taken from there
		int n = 0; Set<Long> sections = new HashSet<>(), chunks = new HashSet<>();
		for (Entity e : level.getAllEntities()) { n++; BlockPos p = e.blockPosition(); sections.add(p.asLong() & BlockPos.asLong(~15, ~15, ~15)); chunks.add(ChunkPos.pack(p.getX() >> 4, p.getZ() >> 4)); }
		int loaded = level.getChunkSource().getLoadedChunksCount(); return n + "," + n + "," + sections.size() + "," + loaded + "," + loaded + ",0,0";
	}
}
