package mcunreal;

import com.mojang.logging.LogUtils;
import it.unimi.dsi.fastutil.longs.*;
import java.util.UUID;
import net.minecraft.network.protocol.game.ClientboundLevelChunkWithLightPacket;
import net.minecraft.server.MinecraftServer;
import net.minecraft.server.level.*;
import net.minecraft.world.level.ChunkPos;
import net.minecraft.world.level.chunk.LevelChunk;
import org.jspecify.annotations.Nullable;
import org.slf4j.Logger;

/**
 * Not in Java, asked for by the user on 2026-12-26: a render distance beyond 32 chunks in his own worlds. Java's server stops at 32 (ChunkMap.MAX_VIEW_DISTANCE), and to keep 50,000 chunks loaded would need far too much
 * memory. So the chunks beyond the normal distance are loaded or made ring by ring at low priority, sent once as an ordinary chunk packet and let go again. The client makes their mesh and forgets the blocks
 * (World/MCWorldManager.cpp). The client says "@far RADIUS" on the console link; what it no longer shows then is sent again when it is wanted again. A new world starts from the beginning.
 */
final class FarChunks {
	private static final Logger LOGGER = LogUtils.getLogger();
	private static final TicketType TICKET = new TicketType(1L << 40, TicketType.FLAG_LOADING); // a record: the unusual time keeps it apart from PLAYER_LOADING; loads, does not tick, is not saved
	private static final int LOADING = 400, PER_TICK = 80, PACKING = 160, LEAVE = 1500; // chunks on their way; packets in one tick; packets being made; chunks on their way out (above 2000 Java puts them away whatever the time, ChunkMap.processUnloads)
	private static final long MOST = Math.max(300, (long) (Runtime.getRuntime().maxMemory() / 1048576.0 * 0.7 / 0.25)); // chunks in memory at any time, neighbours included: about 200 KB each (measured). 128 chunks need about 31,000: a ring of loaded ones and eleven rings of neighbours on both sides; what is really used says live()
	private static final int WRITING = (int) Math.max(1500, MOST / 13); // chunks that wait to be packed and written; about 600 go out in a second, and leaving the world waits for them
	private static final long NANOS = 6_000_000L, UNTIL = 25_000_000L; // of the server thread in one tick, and how long the whole tick may get by it
	// The packets are made beside the tick: such a chunk stands still (its ticket only loads it), it stays held until its packet is sent, and reading it is all that is done.
	private record Packed(ServerLevel level, LevelChunk chunk, @Nullable ClientboundLevelChunkWithLightPacket packet) {}
	private final java.util.concurrent.ExecutorService packers = java.util.concurrent.Executors.newFixedThreadPool(2, r -> { Thread t = new Thread(r, "Far chunk packer"); t.setDaemon(true); t.setPriority(Thread.MIN_PRIORITY + 1); return t; });
	private final java.util.concurrent.ConcurrentLinkedQueue<Packed> packed = new java.util.concurrent.ConcurrentLinkedQueue<>(); private int packing;
	private static final java.util.List<java.lang.management.MemoryPoolMXBean> POOLS = java.lang.management.ManagementFactory.getMemoryPoolMXBeans().stream().filter(b -> b.getType() == java.lang.management.MemoryType.HEAP && b.getCollectionUsage() != null).toList();
	private boolean full; private int lookFull;
	private final java.util.ArrayList<ChunkHolder> hidden = new java.util.ArrayList<>();
	private String why = ""; // what the search waits for, for the state line
	private final MinecraftServer server;
	private volatile int radius;
	private volatile boolean fresh;
	private int shown = -1; // the radius the last rings were counted for
	private @Nullable ServerLevel level;
	private @Nullable ChunkTrackingView view;
	private int look = 10; private boolean nearFirst, sendFirst, filled; private int lastMissing = -1; private long missingSince; // filled: the normal chunks around the player were complete once
	private int centerX, centerZ, ring, step; // ring: how far out the search is
	private int[] order = {}; private int orderFar = -1; // the offsets of all chunks inside the distance, nearest first (x in the low half, z in the high half)
	private final LongOpenHashSet sent = new LongOpenHashSet(), loading = new LongOpenHashSet();
	private final LongArrayFIFOQueue held = new LongArrayFIFOQueue(); // done, but still loaded: the next ring needs its neighbours
	private final it.unimi.dsi.fastutil.longs.LongArrayFIFOQueue needed = new LongArrayFIFOQueue(); private int most; // most: the highest number of chunks in memory so far
	private int mostWriting; private volatile boolean idle; // idle: all is sent
	private final java.util.ArrayDeque<ServerLevel> oldLevels = new java.util.ArrayDeque<>(); private final LongArrayFIFOQueue oldChunks = new LongArrayFIFOQueue(); // held in a dimension the player has left; let go step by step
	private long count, began;

	FarChunks(MinecraftServer server) { this.server = server; }

	void want(int radius) { this.radius = Math.min(radius, 256); }

	int wanted() { return this.radius; }

	void again() { this.fresh = true; } // the client's options changed what lies in its meshes

	/** The client lacks these although nothing is on its way any more ("@far need x z x z ...", without numbers: everything): whatever the cause, they are sent again. */
	void need(String[] w) { if (!this.idle) return; if (w.length == 2) this.fresh = true; for (int i = 2; i + 1 < w.length; i += 2) this.needed.enqueue(ChunkPos.pack(Integer.parseInt(w[i]), Integer.parseInt(w[i + 1]))); }

	private void sendNeeded(ServerPlayer p, ServerChunkCache source) {
		int count = 0, from = Integer.MAX_VALUE;
		while (!this.needed.isEmpty()) {
			long k = this.needed.dequeueLong(); int x = ChunkPos.getX(k), z = ChunkPos.getZ(k); if (this.loading.contains(k)) continue; count++;
			if (p.getChunkTrackingView().contains(x, z)) { LevelChunk c = source.getChunkNow(x, z); if (c != null && !p.connection.chunkSender.isPending(k)) p.connection.chunkSender.markChunkPendingToSend(c); continue; }
			this.sent.remove(k); from = Math.min(from, (int) this.away(x, z));
		}
		if (from <= this.ring) this.from(from - 1);
		if (count > 0) LOGGER.info("Far chunks: the client lacks {}, sent again", count);
	}

	// Chunks on their way out, and chunks that wait to be packed and written: not in ChunkMap.size(), and without a limit they grew until the memory was full.
	private static int leaving(ServerChunkCache source) { try { return ((it.unimi.dsi.fastutil.longs.Long2ObjectLinkedOpenHashMap<?>) LEAVING.get(source.chunkMap)).size(); } catch (IllegalAccessException e) { throw new IllegalStateException(e); } }
	private static int writing(ServerChunkCache source) { try { return ((java.util.concurrent.atomic.AtomicInteger) WRITES.get(source.chunkMap)).get(); } catch (IllegalAccessException e) { throw new IllegalStateException(e); } }
	private static final java.lang.reflect.Field LEAVING = field("pendingUnloads"), WRITES = field("activeChunkWrites"), VISIBLE = field("visibleChunkMap"), ACCESSIBLE = field(ChunkHolder.class, "wasAccessibleSinceLastSave");
	private static java.lang.reflect.Field field(String name) { return field(ChunkMap.class, name); }
	private static java.lang.reflect.Field field(Class<?> in, String name) { try { java.lang.reflect.Field f = in.getDeclaredField(name); f.setAccessible(true); return f; } catch (NoSuchFieldException e) { throw new IllegalStateException(e); } }

	/** Whether the memory is nearly used up, by what was left after the last collection: the garbage since then does not count (it did, and stopped everything although there was room). */
	private boolean full() {
		if (++this.lookFull < 10) return this.full; this.lookFull = 0; long live = 0, most = Runtime.getRuntime().maxMemory(), used = Runtime.getRuntime().totalMemory() - Runtime.getRuntime().freeMemory();
		for (var b : POOLS) live += b.getCollectionUsage().getUsed();
		return this.full = Math.min(live, used) > most * 0.8 || used > most * 0.97;
	}

	/**
	 * Chunks that nobody has ever been near are left out when the game saves: they are written when they are let go, and if that never happens they are made again just the same.
	 * All at once they stopped the server (thousands were copied in one tick), and the distance stood still until they were written.
	 */
	void hide() {
		if (this.level == null || this.radius == 0) return;
		try { for (ChunkHolder h : ((Long2ObjectLinkedOpenHashMap<ChunkHolder>) VISIBLE.get(this.level.getChunkSource().chunkMap)).values()) if (h.wasAccessibleSinceLastSave() && h.getTicketLevel() > 32 && h.getLatestChunk() instanceof LevelChunk c && c.getInhabitedTime() == 0L) { ACCESSIBLE.setBoolean(h, false); this.hidden.add(h); } }
		catch (IllegalAccessException e) { throw new IllegalStateException(e); }
	}
	void show() { try { for (ChunkHolder h : this.hidden) ACCESSIBLE.setBoolean(h, true); } catch (IllegalAccessException e) { throw new IllegalStateException(e); } this.hidden.clear(); }

	private void pack(LevelChunk chunk) {
		ServerLevel level = this.level; this.packing++;
		this.packers.execute(() -> {
			ClientboundLevelChunkWithLightPacket packet = null;
			try { packet = new ClientboundLevelChunkWithLightPacket(chunk, level.getLightEngine(), null, null); } catch (Throwable t) { LOGGER.warn("Far chunks: the packet of {} is made again on the server's thread: {}", chunk.getPos(), t.toString()); }
			this.packed.add(new Packed(level, chunk, packet));
		});
	}

	/** Sends what the packers have finished. */
	private int sendPacked(@Nullable ServerPlayer p) {
		int out = 0;
		for (Packed d; out < PER_TICK && (d = this.packed.poll()) != null;) {
			this.packing--; long k = d.chunk.getPos().pack(); int x = d.chunk.getPos().x(), z = d.chunk.getPos().z();
			if (p == null || d.level != this.level || p.level() != d.level) { this.oldLevels.add(d.level); this.oldChunks.enqueue(k); continue; } // the player has gone to another dimension
			this.held.enqueue(k);
			if (p.getChunkTrackingView().contains(x, z) || !this.inside(x, z, this.radius)) { this.sent.remove(k); continue; } // the player has moved: a normal one now, or too far away
			p.connection.send(d.packet != null ? d.packet : new ClientboundLevelChunkWithLightPacket(d.chunk, d.level.getLightEngine(), null, null)); out++; this.count++;
		}
		return out;
	}

	void tick(@Nullable UUID owner, long tickBegan) {
		for (int i = 0; i < 100 && System.nanoTime() - tickBegan < UNTIL && !this.oldLevels.isEmpty() && writing(this.oldLevels.peek().getChunkSource()) < 1000; i++) this.oldLevels.poll().getChunkSource().removeTicketWithRadius(TICKET, ChunkPos.unpack(this.oldChunks.dequeueLong()), 0);
		ServerPlayer p = owner == null || this.server.getPlayerList() == null ? null : this.server.getPlayerList().getPlayer(owner);
		if (p == null || p.level() != this.level) {
			if (this.level != null) { for (long k : this.loading) this.held.enqueue(k); while (!this.held.isEmpty()) { this.oldLevels.add(this.level); this.oldChunks.enqueue(this.held.dequeueLong()); } }
			this.loading.clear(); this.sent.clear(); this.count = 0; this.filled = false; this.lastMissing = -1; this.look = 10; this.began = System.nanoTime(); this.level = p == null ? null : p.level(); if (p != null) this.center(p);
		}
		if (this.fresh && p != null) { this.fresh = false; this.sent.clear(); this.sent.addAll(this.loading); this.shown = -1; }
		if (this.radius != this.shown && p != null) { this.shown = this.radius; this.filled = false; this.lastMissing = -1; this.look = 10; this.center(p); }
		this.sendPacked(p);
		int near = this.server.getPlayerList() == null ? 0 : this.server.getPlayerList().getViewDistance(), far = this.radius; if (p == null || far <= near) return;
		if (p.chunkPosition().x() != this.centerX || p.chunkPosition().z() != this.centerZ || !p.getChunkTrackingView().equals(this.view)) this.center(p); // the view follows a little after the place
		ServerChunkCache source = this.level.getChunkSource(); this.countMissing(p, source, near); this.sendNeeded(p, source); long now = System.nanoTime(), end = Math.min(now + NANOS, Math.max(tickBegan + UNTIL, now + 1_000_000L));
		double low = Double.MAX_VALUE; for (long k : this.loading) low = Math.min(low, this.away(ChunkPos.getX(k), ChunkPos.getZ(k))); // strictly outwards: nothing is sent far ahead of the nearest one still on its way, even if it lies ready on the disk
		if (!this.nearFirst && !this.sendFirst) for (LongIterator it = this.loading.iterator(); it.hasNext() && this.packing < PACKING && System.nanoTime() < end;) {
			long k = it.nextLong(); int x = ChunkPos.getX(k), z = ChunkPos.getZ(k); if (this.away(x, z) > low + 3.0) continue; LevelChunk chunk = source.getChunkNow(x, z); if (chunk == null) continue;
			it.remove(); this.pack(chunk);
		}
		int writing = writing(source), leaving = leaving(source), memory = source.chunkMap.size() + leaving + writing; this.most = Math.max(this.most, memory); this.mostWriting = Math.max(this.mostWriting, writing);
		if (leaving < LEAVE) this.letGo(this.idle ? 0 : Math.max(400, 16 * this.ring), this.idle ? 20 : 100); this.idle = this.loading.isEmpty() && this.packing == 0 && this.step >= this.order.length;
		boolean full = this.full(), tight = memory > MOST;
		this.why = this.idle ? "" : this.nearFirst || this.sendFirst ? "near" : full ? "memory" : writing > WRITING ? "disk" : leaving >= LEAVE ? "leaving" : tight ? "tight" : "";
		if (writing > WRITING || full || leaving >= LEAVE) return; // new land is made faster than it is packed and written: the disk sets the pace. What is held stays, or all its neighbours would have to be written at once as well
		if (tight) { if (!this.loading.isEmpty()) return; this.letGo(0, 40); if (writing > 200) return; } // little memory: in small steps
		float ms = this.server.getCurrentSmoothedTickTime(); int atOnce = ms > 35.0F ? 40 : ms > 25.0F ? 160 : LOADING; // the game itself comes first: fewer at a time then
		while (this.loading.size() < (tight ? 16 : this.nearFirst ? 40 : atOnce) && this.step < this.order.length && System.nanoTime() < end) {
			int o = this.order[this.step++], dx = (short) o, dz = o >> 16, x = this.centerX + dx, z = this.centerZ + dz; this.ring = (int) Math.sqrt(dx * dx + dz * dz);
			if (this.step == this.order.length) LOGGER.info("Far chunks: {} sent up to {} in {} s, at most {} chunks in memory, {} of them waiting to be written", this.count, far, (System.nanoTime() - this.began) / 1_000_000_000L, this.most, this.mostWriting);
			long k = ChunkPos.pack(x, z); if (this.sent.contains(k)) continue;
			if (p.getChunkTrackingView().contains(x, z)) { if (source.chunkMap.getChunkToSend(k) != null && !p.connection.chunkSender.isPending(k)) this.sent.add(k); continue; } // a normal one: the client has it and keeps it by itself when it goes out of sight
			this.sent.add(k); this.loading.add(k); source.addTicketWithRadius(TICKET, ChunkPos.unpack(k), 0);
		}
	}

	/** As long as normal chunks are missing or not sent yet, no far one goes out: at first until all are there, later only when many are missing (a teleport), or somebody who flies would never see the distance change. */
	private void countMissing(ServerPlayer p, ServerChunkCache source, int near) {
		if (++this.look < 10) return; this.look = 0; int missing = 0, unloaded = 0; long now = System.nanoTime();
		for (int dz = -near - 1; dz <= near + 1; dz++) for (int dx = -near - 1; dx <= near + 1; dx++) {
			int x = this.centerX + dx, z = this.centerZ + dz; if (!p.getChunkTrackingView().contains(x, z)) continue; if (source.getChunkNow(x, z) == null) { missing++; unloaded++; } else if (p.connection.chunkSender.isPending(ChunkPos.pack(x, z))) missing++;
		}
		if (missing != this.lastMissing) { this.lastMissing = missing; this.missingSince = now; }
		boolean stuck = now - this.missingSince > 10_000_000_000L; if (missing == 0 || stuck) this.filled = true;
		this.nearFirst = !stuck && unloaded > (this.filled ? 60 : 0); this.sendFirst = !stuck && missing > 400; // the first far ones are loaded while the last normal ones go out, and follow them at once
	}

	/** Starts the search again at this distance. A circle after the other: with squares their corners waited for the sides and held everything up. */
	private void from(int distance) {
		int far = this.radius;
		if (far != this.orderFar) {
			this.orderFar = far; it.unimi.dsi.fastutil.ints.IntArrayList all = new it.unimi.dsi.fastutil.ints.IntArrayList();
			for (int dz = -far; dz <= far; dz++) for (int dx = -far; dx <= far; dx++) if (dx * dx + dz * dz <= far * far) all.add(dz << 16 | dx & 0xFFFF);
			this.order = all.toIntArray(); it.unimi.dsi.fastutil.ints.IntArrays.quickSort(this.order, (a, b) -> Integer.compare(square(a), square(b)));
		}
		int d = Math.max(0, distance), low = 0, high = this.order.length; while (low < high) { int mid = low + high >>> 1; if (square(this.order[mid]) < d * d) low = mid + 1; else high = mid; }
		this.step = low; this.ring = d;
	}
	private static int square(int o) { int dx = (short) o, dz = o >> 16; return dx * dx + dz * dz; }

	private double away(int x, int z) { double dx = x - this.centerX, dz = z - this.centerZ; return Math.sqrt(dx * dx + dz * dz); }

	private boolean inside(int x, int z, int far) { long dx = x - this.centerX, dz = z - this.centerZ; return dx * dx + dz * dz <= (long) far * far; }

	private void center(ServerPlayer p) {
		this.view = p.getChunkTrackingView(); this.centerX = p.chunkPosition().x(); this.centerZ = p.chunkPosition().z(); this.from((int) (this.server.getPlayerList().getViewDistance() * 0.7)); // the normal chunks are a circle, the rings are squares
		 int keep = this.radius == 0 ? 0 : this.radius + 2;
		for (LongIterator it = this.sent.iterator(); it.hasNext();) { long k = it.nextLong(); if (!this.inside(ChunkPos.getX(k), ChunkPos.getZ(k), keep)) it.remove(); } // the client drops them at the same distance
	}

	private void letGo(int keep, int atMost) { for (int i = 0; i < atMost && this.held.size() > keep; i++) this.level.getChunkSource().removeTicketWithRadius(TICKET, ChunkPos.unpack(this.held.dequeueLong()), 0); }

	String state() { return "far=" + this.radius + " ring=" + this.ring + " sent=" + this.count + " loading=" + this.loading.size() + " packing=" + this.packing + " wait=" + this.why + " held=" + this.held.size() + " loaded=" + (this.level == null ? 0 : this.level.getChunkSource().chunkMap.size()) + " writing=" + (this.level == null ? 0 : writing(this.level.getChunkSource())) + "/" + this.mostWriting + " most=" + this.most + " of " + MOST + " missing=" + this.lastMissing + " heap=" + (Runtime.getRuntime().totalMemory() - Runtime.getRuntime().freeMemory() >> 20); }
}
