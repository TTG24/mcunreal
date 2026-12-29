package mcunreal;

import com.mojang.logging.LogUtils;
import io.netty.buffer.ByteBuf;
import io.netty.channel.*;
import java.io.*;
import java.lang.reflect.Field;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.function.BiConsumer;
import net.minecraft.core.BlockPos;
import net.minecraft.network.*;
import net.minecraft.network.protocol.common.*;
import net.minecraft.network.protocol.game.*;
import net.minecraft.resources.Identifier;
import net.minecraft.server.MinecraftServer;
import net.minecraft.server.level.*;
import net.minecraft.util.debugchart.*;
import net.minecraft.world.entity.MobCategory;
import net.minecraft.world.level.*;
import net.minecraft.world.level.chunk.*;
import net.minecraft.world.level.chunk.status.ChunkStatus;
import net.minecraft.world.level.levelgen.*;
import net.minecraft.world.level.levelgen.densityfunction.SamplerContext;
import org.slf4j.Logger;

/**
 * The values Java's F3 screen reads straight from its integrated server (DebugEntryTps, ChunkSourceStats, SpawnCounts, ChunkGeneration, Heightmap, LocalDifficulty, ChunkLoadStatus) and the
 * tick times of its chart, sent to the owner over the plugin channel "mcunreal:debug" while his F3 is open (Gui/MCServerDebug.cpp reads them; the Paper plugin in tools/serverdebug sends the same).
 */
final class F3Values {
	private static final Logger LOGGER = LogUtils.getLogger();
	private static final Identifier CHANNEL = Identifier.parse("mcunreal:debug");
	private static final List<ChunkStatus> STATUSES = Arrays.asList(ChunkStatus.EMPTY, ChunkStatus.STRUCTURE_STARTS, ChunkStatus.STRUCTURE_REFERENCES, ChunkStatus.NOISE_BIOMES, ChunkStatus.BIOMES, ChunkStatus.TERRAIN,
		ChunkStatus.FEATURES, ChunkStatus.INITIALIZE_LIGHT, ChunkStatus.LIGHT, ChunkStatus.SPAWN, ChunkStatus.FULL); // LevelLoadingScreen.COLORS
	private final MinecraftServer server;
	private volatile Channel channel;
	private volatile UUID owner;
	private volatile boolean wanted;
	private boolean failed;
	private int wait, packetId = -1;

	F3Values(MinecraftServer server) { this.server = server; }

	/** DebugScreenOverlay.getTickTimeLogger: the chart's samples, always taken as in Java. */
	final SampleLogger tickTimes = new AbstractSampleLogger(TpsDebugDimensions.values().length, new long[TpsDebugDimensions.values().length]) {
		@Override
		protected void useSample() { ServerPlayer p = F3Values.this.player(); if (p != null && F3Values.this.wanted) p.connection.send(new ClientboundDebugSamplePacket(this.sample.clone(), RemoteDebugSampleType.TICK_TIME)); }
	};

	private ServerPlayer player() { return this.owner == null || this.server.getPlayerList() == null ? null : this.server.getPlayerList().getPlayer(this.owner); }

	/** The owner's connection, when he enters the world. Java's is a memory channel: no read timeout on either side, and the server reads the F3 wish from the client itself. */
	void attach(Connection connection, UUID owner) {
		this.owner = owner; this.wanted = false;
		try {
			Field f = Connection.class.getDeclaredField("channel"); f.setAccessible(true); Channel c = (Channel) f.get(connection); this.channel = c;
			c.eventLoop().execute(() -> {
				if (c.pipeline().get(HandlerNames.TIMEOUT) != null) c.pipeline().remove(HandlerNames.TIMEOUT);
				if (c.pipeline().get("mcunreal") == null) c.pipeline().addBefore(HandlerNames.PACKET_HANDLER, "mcunreal", new ChannelInboundHandlerAdapter() {
					@Override
					public void channelRead(ChannelHandlerContext ctx, Object message) throws Exception { // the client says "minecraft:register" for this channel only; the game drops the rest of the payload
						if (message instanceof ServerboundCustomPayloadPacket p) switch (p.payload().type().id().toString()) { case "minecraft:register" -> F3Values.this.wanted = true; case "minecraft:unregister" -> F3Values.this.wanted = false; default -> { } }
						super.channelRead(ctx, message);
					}
				});
			});
		} catch (ReflectiveOperationException e) { LOGGER.warn("No F3 values", e); }
	}

	void tick() {
		if (!this.wanted || this.failed || ++this.wait < 5) return;
		this.wait = 0; ServerPlayer p = this.player(); if (p == null) return;
		try { this.send(sample(p)); } catch (Throwable t) { this.failed = true; LOGGER.warn("F3 values stopped", t); }
	}

	private void send(byte[] data) { // the game itself can only send payloads it knows, so this one goes in behind its encoder
		if (this.packetId < 0) GameProtocols.CLIENTBOUND_TEMPLATE.details().listPackets((type, id) -> { if (type == CommonPacketTypes.CLIENTBOUND_CUSTOM_PAYLOAD) this.packetId = id; });
		Channel c = this.channel; int id = this.packetId;
		c.eventLoop().execute(() -> {
			ChannelHandlerContext encoder = c.pipeline().context(HandlerNames.ENCODER); if (encoder == null || !c.isOpen()) return;
			ByteBuf b = c.alloc().buffer(data.length + 24); byte[] name = CHANNEL.toString().getBytes(StandardCharsets.UTF_8); VarInt.write(b, id); VarInt.write(b, name.length); b.writeBytes(name).writeBytes(data); encoder.writeAndFlush(b);
		});
	}

	private static byte[] sample(ServerPlayer player) throws IOException {
		ByteArrayOutputStream bytes = new ByteArrayOutputStream(4096); DataOutputStream o = new DataOutputStream(bytes); ServerLevel level = player.level(); MinecraftServer server = level.getServer(); ServerChunkCache source = level.getChunkSource(); BlockPos feet = player.blockPosition();
		o.writeByte(1); o.writeFloat(server.getCurrentSmoothedTickTime()); o.writeBoolean(server.tickRateManager().isSprinting());
		o.writeInt(source.getLoadedChunksCount()); o.writeUTF(level.getEntityManager().gatherStats());
		NaturalSpawner.SpawnState s = source.getLastSpawnState(); o.writeBoolean(s != null);
		if (s != null) { o.writeInt(s.getSpawnableChunkCount()); MobCategory[] all = MobCategory.values(); o.writeByte(all.length); for (MobCategory c : all) { o.writeUTF(c.getDebugName()); o.writeInt(s.getMobCategoryCounts().getInt(c)); } }
		LevelChunk chunk = source.getChunkNow(feet.getX() >> 4, feet.getZ() >> 4); List<String[]> facts = new ArrayList<>(); BiConsumer<String, String> add = (k, v) -> facts.add(new String[] { k, v });
		SamplerContext context = SamplerContext.builder().enableCaches().build(); ChunkGenerator generator = source.getGenerator(); RandomState random = source.randomState();
		generator.addDebugScreenInfo(add, random, feet, context); generator.getBiomeSource().addDebugInfo(add, feet, random.createClimateSampler(context)); if (chunk != null && chunk.isOldNoiseGeneration()) add.accept("Blending", "Old");
		o.writeByte(facts.size()); for (String[] f : facts) { o.writeUTF(f[0]); o.writeUTF(f[1]); }
		o.writeBoolean(chunk != null); if (chunk != null) { o.writeLong(chunk.getInhabitedTime()); for (Heightmap.Types t : Heightmap.Types.values()) o.writeInt(chunk.getHeight(t, feet.getX(), feet.getZ())); }
		int radius = 16 + ChunkLevel.RADIUS_AROUND_FULL_CHUNK; o.writeByte(radius); for (int x = -radius; x <= radius; x++) for (int z = -radius; z <= radius; z++) o.writeByte(STATUSES.indexOf(source.chunkMap.getLatestStatus(ChunkPos.pack((feet.getX() >> 4) + x, (feet.getZ() >> 4) + z))));
		return bytes.toByteArray();
	}
}
