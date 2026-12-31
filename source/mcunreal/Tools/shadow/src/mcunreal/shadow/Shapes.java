package mcunreal.shadow;

import com.mojang.blaze3d.systems.RenderSystem;
import com.mojang.blaze3d.vertex.*;
import com.mojang.renderpearl.api.buffers.GpuBuffer;
import com.mojang.renderpearl.api.textures.GpuTexture;
import java.nio.*;
import java.util.*;
import mcunreal.shadow.door.*;
import net.minecraft.client.Minecraft;
import net.minecraft.client.renderer.*;
import net.minecraft.client.renderer.entity.*;
import net.minecraft.client.renderer.entity.state.EntityRenderState;
import net.minecraft.client.renderer.feature.*;
import net.minecraft.client.renderer.feature.phase.*;
import net.minecraft.client.renderer.feature.submit.SubmitNode;
import net.minecraft.client.renderer.rendertype.RenderType;
import net.minecraft.client.renderer.state.level.CameraRenderState;
import net.minecraft.client.renderer.texture.*;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.resources.Identifier;
import net.minecraft.world.entity.Entity;
import net.minecraft.world.entity.player.Player;
import net.minecraft.world.level.block.entity.BlockEntity;
import net.minecraft.world.phys.Vec3;

/**
 * Creatures and blocks that a mod draws by its own code. The mod draws them here as in Minecraft; the finished faces do not go to the graphics card but over the line, with the pictures they wear, and MCUnreal puts them where the creature stands there.
 * Only what is not Minecraft's own: a creature of a mod, one whose drawing a mod has taken over, and what a mod adds to Minecraft's creatures.
 */
public final class Shapes {
	private Shapes() {}
	private static final int WHOLE = 0, BLOCK = 1, MORE = 2, FREE = 3; // MORE: only what a mod adds, the creature itself is drawn by MCUnreal
	private static final double FAR = 96, FAR_BLOCK = 64; private static final int MOST = 120;
	private static final class Sent { int hash; long at; int round; }
	private static final Map<Long, Sent> creatures = new HashMap<>(), blocks = new HashMap<>(); private static int round; private static long scanned; private static final List<BlockEntity> near = new ArrayList<>(); private static int wrong;
	private static final Map<Object, Integer> kinds = new IdentityHashMap<>(); // of a drawer: 0 Minecraft's, 1 a mod's, 2 Minecraft's with something added

	// ---- who draws it?
	private static boolean ours(String name) { return name.startsWith("net.minecraft.") || name.startsWith("com.mojang."); }
	private static boolean changed(Class<?> k) { // a mod has put its own code into it
		for (; k != null && k != Object.class; k = k.getSuperclass()) { String n = k.getSimpleName(); if (n.equals("LivingEntityRenderer") || n.equals("EntityRenderer") || n.equals("MobRenderer") || n.equals("AgeableMobRenderer") || n.equals("EntityModel") || n.equals("Model") || n.equals("HumanoidModel") || n.equals("AvatarRenderer")) return false; if (Shadow.mixed(k) != null) return true; } return false;
	}
	private static int kind(Object drawer) {
		return kinds.computeIfAbsent(drawer, d -> { if (!ours(d.getClass().getName())) return 1; if (changed(d.getClass())) return 1; if (d instanceof LivingEntityRenderer<?, ?, ?> l) { if (!(d instanceof net.minecraft.client.renderer.entity.player.AvatarRenderer<?>) && (!ours(l.getModel().getClass().getName()) || changed(l.getModel().getClass()))) return 1; for (Object y : ((LayersDoor) l).mcunreal$layers()) if (added(y)) return 2; } return 0; });
	}
	public static boolean added(Object layer) { String n = layer.getClass().getName(); return !ours(n) && !n.startsWith("net.neoforged.neoforge.") && !n.startsWith("net.minecraftforge."); }
	/** While only the additions are wanted: everything else goes to a place that nobody looks at. */
	private static final class Gate extends SubmitNodeStorage { private final SubmitNodeCollection nowhere = new SubmitNodeCollection(false, new TranslucentFeatureRenderPhase()); @Override public SubmitNodeCollection order(int n) { return onlyAdded && !inside ? nowhere : super.order(n); } }
	public static boolean onlyAdded, inside;

	// ---- once a frame
	static void step(Minecraft c, Vec3 eye, boolean outside) {
		if (c.level == null || c.player == null) { if (!creatures.isEmpty() || !blocks.isEmpty()) forget(); else Extras.forget(); return; } if (c.level.tickRateManager() != null && c.isPaused()) return;
		long now = System.nanoTime(); float part = c.getDeltaTracker().getGameTimeDeltaPartialTick(true); CameraRenderState camera = null; ++round; var all = c.getEntityRenderDispatcher(); int n = 0; camera = camera(c, eye, all, part); Extras.step(c, camera, part);
		for (Entity e : c.level.entitiesForRendering()) {
			if (e == c.player && !outside) continue; double far = e.distanceToSqr(eye); if (far > FAR * FAR || n >= MOST) continue; EntityRenderer<? super Entity, ?> d = all.getRenderer(e); if (d == null) continue; boolean strange = !BuiltInRegistries.ENTITY_TYPE.getKey(e.getType()).getNamespace().equals("minecraft");
			int k = strange ? 1 : kind(d); if (k == 0) continue; ++n; if (camera == null) camera = camera(c, eye, all, part); Sent s = creatures.computeIfAbsent((long) e.getId(), x -> new Sent()); s.round = round; if (now - s.at < pause(far)) continue; s.at = now; boolean more = k == 2;
			try { Gate g = new Gate(); onlyAdded = more; inside = false; EntityRenderState state = all.extractEntity(e, part); all.submit(state, camera, 0, 0, 0, new PoseStack(), g); onlyAdded = false; send(c, more ? MORE : WHOLE, e.getId(), g, s, state.shadowRadius); }
			catch (Throwable t) { onlyAdded = false; if (wrong++ < 5) Shadow.LOGGER.warn("A mod could not draw {}", e, t); kinds.put(d, 0); }
		}
		gone(creatures, WHOLE); blocks(c, eye, part, camera, now); free(c, camera, now);
	}
	// ---- what mods draw into the world without a creature or a block: areas, beams, frames
	private static final Sent loose = new Sent(); private static int asks = -1, nextAsk; private static boolean drew;
	private static Object answers(Class<?> of, Map<String, Object> with) { return java.lang.reflect.Proxy.newProxyInstance(Shapes.class.getClassLoader(), new Class<?>[] { of }, (me, what, x) -> { Object v = with.get(what.getName()); if (v != null) return v; if (what.isDefault()) return java.lang.reflect.InvocationHandler.invokeDefault(me, what, x); return switch (what.getName()) { case "hashCode" -> System.identityHashCode(me); case "equals" -> me == x[0]; case "toString" -> "MCUnreal"; default -> null; }; }); }
	private static void fabric(String events, String name, String with, Map<String, Object> says) throws ReflectiveOperationException { String at = "net.fabricmc.fabric.api.client.rendering.v1.level."; Object e = Class.forName(at + events).getField(name).get(null), all = Class.forName("net.fabricmc.fabric.api.event.Event").getMethod("invoker").invoke(e); Class<?> ctx = Class.forName(at + with); for (Class<?> i : all.getClass().getInterfaces()) for (var m : i.getMethods()) if (m.getParameterCount() == 1 && m.getParameterTypes()[0].isAssignableFrom(ctx)) { m.setAccessible(true); m.invoke(all, answers(ctx, says)); return; } }
	private static void free(Minecraft c, CameraRenderState camera, long now) {
		if (nextAsk-- <= 0) { nextAsk = 200; asks = Shadow.listened("net.fabricmc.fabric.api.client.rendering.v1.level.LevelRenderEvents", "COLLECT_SUBMITS") ? 1 : Shadow.hears("net.neoforged.neoforge.client.event.SubmitCustomGeometryEvent") ? 2 : 0; if (!drew) { drew = true; Shadow.LOGGER.info("Mods draw into the world: {}", asks); } } if (asks <= 0 || now - loose.at < 30_000_000L) return; loose.at = now; var state = c.gameRenderer.gameRenderState().levelRenderState; Gate g = new Gate(); PoseStack at = new PoseStack(); Vec3 eye = c.gameRenderer.mainCamera().position();
		try {
			c.gameRenderer.mainCamera().extractRenderState(state.cameraRenderState, c.getDeltaTracker()); if (asks == 1) { var base = new HashMap<String, Object>(Map.of("gameRenderer", c.gameRenderer, "levelRenderer", c.levelRenderer, "levelState", state, "level", c.level, "camera", c.gameRenderer.mainCamera(), "deltaTracker", c.getDeltaTracker())); fabric("LevelExtractionEvents", "END_EXTRACTION", "LevelExtractionContext", base); base.put("submitNodeCollector", g); base.put("poseStack", at); fabric("LevelRenderEvents", "COLLECT_SUBMITS", "LevelSubmitContext", base); }
			else { Object bus = Class.forName("net.neoforged.neoforge.common.NeoForge").getField("EVENT_BUS").get(null); var post = Class.forName("net.neoforged.bus.api.IEventBus").getMethod("post", Class.forName("net.neoforged.bus.api.Event")); post.invoke(bus, Class.forName("net.neoforged.neoforge.client.event.SubmitCustomGeometryEvent").getConstructors()[0].newInstance(state, g, at, List.of())); }
			var block = net.minecraft.core.BlockPos.containing(eye); shift = new float[] { (float) (eye.x - block.getX()), (float) (eye.y - block.getY()), (float) (eye.z - block.getZ()) }; send(c, FREE, block.asLong(), g, loose, 0);
		} catch (Throwable t) { if (wrong++ < 5) Shadow.LOGGER.warn("A mod could not draw into the world", t instanceof java.lang.reflect.InvocationTargetException i ? i.getCause() : t); if (wrong >= 5) asks = -1; } finally { shift = null; }
	}
	private static float[] shift; // these are drawn around the eye, and sent around the block it is in
	private static long pause(double far) { return far < 24 * 24 ? 30_000_000L : far < 48 * 48 ? 60_000_000L : 150_000_000L; }
	private static void blocks(Minecraft c, Vec3 eye, float part, CameraRenderState camera, long now) {
		var all = c.getBlockEntityRenderDispatcher();
		if (now - scanned > 500_000_000L) { scanned = now; near.clear(); int cx = (int) Math.floor(eye.x) >> 4, cz = (int) Math.floor(eye.z) >> 4, r = (int) FAR_BLOCK / 16; for (int x = cx - r; x <= cx + r; ++x) for (int z = cz - r; z <= cz + r; ++z) { var chunk = c.level.getChunkSource().getChunk(x, z, net.minecraft.world.level.chunk.status.ChunkStatus.FULL, false); if (chunk instanceof net.minecraft.world.level.chunk.LevelChunk full) for (BlockEntity b : full.getBlockEntities().values()) { var d = all.getRenderer(b); if (d != null && kind(d) == 1) near.add(b); } } }
		if (near.isEmpty() && blocks.isEmpty()) return; if (camera == null) camera = camera(c, eye, c.getEntityRenderDispatcher(), part); all.prepare(eye);
		for (BlockEntity b : near) {
			if (b.isRemoved()) continue; Vec3 at = Vec3.atCenterOf(b.getBlockPos()); double far = at.distanceToSqr(eye); Sent s = blocks.computeIfAbsent(b.getBlockPos().asLong(), x -> new Sent()); s.round = round; if (now - s.at < pause(far)) continue; s.at = now;
			try { var state = all.tryExtractRenderState(b, part, null, false); SubmitNodeStorage g = new SubmitNodeStorage(); if (state != null) all.submit(state, new PoseStack(), g, camera); send(c, BLOCK, b.getBlockPos().asLong(), g, s, 0); }
			catch (Throwable t) { if (wrong++ < 5) Shadow.LOGGER.warn("A mod could not draw {}", b, t); var d = all.getRenderer(b); if (d != null) kinds.put(d, 0); }
		}
		gone(blocks, BLOCK);
	}
	private static void gone(Map<Long, Sent> of, int kind) { for (var i = of.entrySet().iterator(); i.hasNext(); ) { var e = i.next(); if (e.getValue().round == round) continue; Shadow.say('v', ByteBuffer.allocate(9).put((byte) kind).putLong(e.getKey()).array()); i.remove(); } }
	static void forget() { Extras.forget(); loose.hash = 0; ++round; gone(creatures, WHOLE); gone(blocks, BLOCK); near.clear(); }
	private static CameraRenderState camera(Minecraft c, Vec3 eye, EntityRenderDispatcher all, float part) {
		var camera = c.gameRenderer.mainCamera(); if (camera.entity() == null) camera.setEntity(c.player); camera.setLevel(c.level); camera.update(c.getDeltaTracker()); CameraRenderState s = new CameraRenderState(); camera.extractRenderState(s, c.getDeltaTracker()); all.prepare(camera, c.crosshairPickEntity); return s;
	}

	// ---- from what a mod has asked for to faces
	/** Set while faces are wanted: Minecraft's own drawers then hand their corners over here (FeatureDoor). */
	public static Faces faces;
	private static void send(Minecraft c, int kind, long who, SubmitNodeStorage from, Sent s, float shadow) {
		var draw = c.gameRenderer.featureRenderDispatcher(); var context = context(c);
		Faces f = new Faces(c); collect(draw, context, from, f); byte[] now = f.done(kind, who, shadow); int hash = Arrays.hashCode(now); if (hash == s.hash) return; s.hash = hash; Shadow.say('V', now);
	}
	/** One face after the other, with the name of its picture as a file: for things that are handed over only once (Models). */
	interface Each { void face(String picture, TextureAtlasSprite sprite, boolean clear, float[][] corners); }
	static void each(Minecraft c, SubmitNodeStorage from, Each to) { Faces f = new Faces(c); f.each = to; collect(c.gameRenderer.featureRenderDispatcher(), context(c), from, f); for (var k : f.open) k.end(); }
	private static FeatureFrameContext context(Minecraft c) { return new FeatureFrameContext(c.gameRenderer.gameRenderState().optionsRenderState, c.font, c.getModelManager().getBlockStateModelSet(), c.getBlockColors(), c.getTextureManager(), c.getAtlasManager(), c.gameRenderer.lightmap(), null); }
	private static void collect(FeatureRenderDispatcher draw, FeatureFrameContext context, SubmitNodeStorage from, Faces f) {
		faces = f; try {
			for (SubmitNodeCollection o : from.getSubmitsPerOrder().values()) for (FeatureRenderPhase<?> p : List.of(o.solid, o.translucentBlocksAndItems, o.translucentModels, o.translucentCustomGeometry, o.oitTranslucent, o.texts, o.afterTerrain, o.shapeOutlines)) if (!p.isEmpty()) { var of = new LinkedHashMap<FeatureRendererType<?>, List<SubmitNode>>(); p.sortInto((node, strict) -> of.computeIfAbsent(node.featureType(), x -> new ArrayList<>()).add(node)); for (var e : of.entrySet()) build(draw, context, e.getKey(), e.getValue()); }
			if (!from.seeThrough().isEmpty()) from.seeThrough().sortInto((node, strict) -> build(draw, context, node.featureType(), List.of(node)));
		} finally { faces = null; }
	}
	@SuppressWarnings({ "unchecked", "rawtypes" }) private static void build(FeatureRenderDispatcher draw, FeatureFrameContext context, FeatureRendererType<?> type, List<SubmitNode> nodes) {
		FeatureRenderer<?> r = ((RenderersDoor) draw).mcunreal$all().get((FeatureRendererType) type); if (r instanceof ShadowFeatureRenderer || r instanceof FlameFeatureRenderer || r instanceof LeashFeatureRenderer || r instanceof GizmoFeatureRenderer) return; // these MCUnreal draws for every creature
		if (r instanceof RenderTypeFeatureRenderer<?>) ((FeatureDoor) r).mcunreal$build(context, (List) nodes);
	}

	/** The number of the picture that lies at a place of a sheet, and where its edges are there; 0: none. */
	static int picture(Identifier sheet, float u, float v, float[] edges) { if (!Pictures.atlas(sheet)) { edges[0] = edges[2] = 0; edges[1] = edges[3] = 1; return Pictures.of(sheet); } TextureAtlasSprite s = Pictures.at(sheet, u, v); if (s == null) return 0; edges[0] = s.getU0(); edges[1] = s.getU1(); edges[2] = s.getV0(); edges[3] = s.getV1(); return Pictures.of(sheet, s); }

	/** All faces of one thing, sorted by the picture they wear. */
	public static final class Faces {
		private static final int CORNER = 32; private final Minecraft c; private final Map<Long, ByteBuffer> of = new LinkedHashMap<>(); private final List<Taker> open = new ArrayList<>(); Each each; Faces(Minecraft c) { this.c = c; }
		public VertexConsumer take(RenderType t) { for (Taker k : open) if (k.type == t) return k; Taker k = new Taker(t); open.add(k); return k; }
		private void face(Taker k, float[][] v) {
			int pic = k.number; TextureAtlasSprite sprite = null; if (k.atlas != null) { float u = 0, w = 0; for (float[] p : v) { u += p[3] / 4; w += p[4] / 4; } sprite = Pictures.at(k.atlas, u, w); if (sprite == null) return; if (each == null) pic = Pictures.of(k.atlas, sprite); }
			if (each != null) { String name = sprite != null ? sprite.contents().name().toString() : k.at == null ? "" : k.at.getPath().startsWith("textures/") && k.at.getPath().endsWith(".png") ? k.at.getNamespace() + ":" + k.at.getPath().substring(9, k.at.getPath().length() - 4) : ""; if (!name.isEmpty() && (k.flags & 2) == 0) { float[][] w = new float[4][]; for (int i = 0; i < 4; ++i) { w[i] = v[i].clone(); if (sprite != null) { w[i][3] = (w[i][3] - sprite.getU0()) / (sprite.getU1() - sprite.getU0()); w[i][4] = (w[i][4] - sprite.getV0()) / (sprite.getV1() - sprite.getV0()); } } each.face(name, sprite, (k.flags & 1) != 0, w); } return; }
			ByteBuffer b = of.computeIfAbsent((long) pic << 8 | k.flags, x -> ByteBuffer.allocate(CORNER * 64)); if (b.remaining() < CORNER * 4) { b = ByteBuffer.allocate(b.capacity() * 2).put(b.flip()); of.put((long) pic << 8 | k.flags, b); }
			if (shift != null) for (int i = 0; i < 4; ++i) { v[i][0] += shift[0]; v[i][1] += shift[1]; v[i][2] += shift[2]; }
			for (float[] p : v) { float u = p[3], w = p[4]; if (sprite != null) { u = (u - sprite.getU0()) / (sprite.getU1() - sprite.getU0()); w = (w - sprite.getV0()) / (sprite.getV1() - sprite.getV0()); } b.putFloat(p[0]).putFloat(p[1]).putFloat(p[2]).putFloat(u).putFloat(w).putInt(Float.floatToRawIntBits(p[5])).put((byte) Math.round(p[6] * 127)).put((byte) Math.round(p[7] * 127)).put((byte) Math.round(p[8] * 127)).put((byte) p[9]).put((byte) p[10]).put((byte) p[11]).putShort((short) 0); }
		}
		byte[] done(int kind, long who, float shadow) { for (Taker k : open) k.end(); int size = 17; for (ByteBuffer b : of.values()) size += 12 + b.position(); ByteBuffer m = ByteBuffer.allocate(size).put((byte) kind).putLong(who).putFloat(shadow).putInt(of.size()); for (var e : of.entrySet()) { m.putInt((int) (e.getKey() >> 8)).putInt((int) (e.getKey() & 255)).putInt(e.getValue().position() / CORNER).put(e.getValue().flip()); } return m.array(); }

		private final class Taker implements VertexConsumer {
			final RenderType type; final boolean bright; final int number, flags; final Identifier atlas, at; final String form; private final List<float[]> v = new ArrayList<>(); private float[] p; private int count;
			Taker(RenderType t) {
				type = t; form = t.primitiveTopology().name(); var setup = (SetupDoor) (Object) ((TypeDoor) t).mcunreal$state(); Identifier at = null; for (var e : setup.mcunreal$textures().entrySet()) if (at == null || e.getKey().equals("Sampler0")) at = ((BindingDoor) e.getValue()).mcunreal$location();
				boolean sheet = at != null && Pictures.atlas(at); atlas = sheet ? at : null; this.at = at; number = at == null ? Pictures.white() : sheet || each != null ? 0 : Pictures.of(at); var pipe = ((TypeDoor) t).mcunreal$pipeline(); boolean adds = false; for (var to : pipe.getColorTargetStates()) if (to != null && to.blendFunction().isPresent() && to.blendFunction().get().color().destFactor().name().equals("ONE")) adds = true; bright = !setup.mcunreal$lit(); var says = pipe.getShaderDefines().flags(); boolean plain = at == null || bright || !t.format().contains("Normal") || says.contains("EMISSIVE") || says.contains("NO_CARDINAL_LIGHTING") || form.contains("LINE");
				flags = (t.hasBlending() ? 1 : 0) | (adds ? 2 : 0) | (plain ? 4 : 0) | (pipe.isCull() ? 0 : 8);
			}
			@Override public VertexConsumer addVertex(float x, float y, float z) { next(); p = new float[] { x, y, z, 0, 0, Float.intBitsToFloat(-1), 0, 1, 0, 0, bright ? 240 : 0, 240 }; return this; }
			private void next() {
				if (p == null) return; v.add(p); p = null; int n = v.size(); ++count; switch (form) {
					case "QUADS" -> { if (n == 4) { face(this, v.toArray(new float[4][])); v.clear(); } }
					case "TRIANGLES" -> { if (n == 3) { tri(v.get(0), v.get(1), v.get(2)); v.clear(); } }
					case "TRIANGLE_STRIP" -> { if (n == 3) { if (count % 2 == 1) tri(v.get(0), v.get(1), v.get(2)); else tri(v.get(1), v.get(0), v.get(2)); v.removeFirst(); } }
					case "TRIANGLE_FAN" -> { if (n == 3) { tri(v.get(0), v.get(1), v.get(2)); v.remove(1); } }
					default -> { if (n == 2) { line(v.get(0), v.get(1)); if (form.endsWith("STRIP")) v.removeFirst(); else v.clear(); } }
				}
			}
			void end() { next(); v.clear(); }
			private void tri(float[] a, float[] b, float[] d) { float[] e = d.clone(); face(this, new float[][] { a.clone(), b.clone(), d.clone(), e }); }
			private void line(float[] a, float[] b) { final float r = 0.006f; float x = b[0] - a[0], y = b[1] - a[1], z = b[2] - a[2]; boolean up = Math.abs(y) > Math.abs(x) + Math.abs(z); for (int i = 0; i < 2; ++i) { float dx = up ? i == 0 ? r : 0 : 0, dy = up ? 0 : i == 0 ? r : 0, dz = up ? i == 0 ? 0 : r : i == 0 ? 0 : Math.abs(x) > Math.abs(z) ? r : 0; if (!up && i == 1 && dz == 0) dx = r; face(this, new float[][] { off(a, -dx, -dy, -dz), off(a, dx, dy, dz), off(b, dx, dy, dz), off(b, -dx, -dy, -dz) }); } }
			private float[] off(float[] of, float x, float y, float z) { float[] q = of.clone(); q[0] += x; q[1] += y; q[2] += z; return q; }
			@Override public VertexConsumer setColor(int r, int g, int b, int a) { return setColor(a << 24 | r << 16 | g << 8 | b); }
			@Override public VertexConsumer setColor(int argb) { p[5] = Float.intBitsToFloat(argb); return this; }
			@Override public VertexConsumer setUv(float u, float w) { p[3] = u; p[4] = w; return this; }
			@Override public VertexConsumer setUv1(int u, int w) { p[9] = w < 8 ? 1 : 0; return this; } // hurt: the upper half of the red-and-white picture
			@Override public VertexConsumer setUv2(int block, int sky) { if (!bright) { p[10] = Math.min(block, 240); p[11] = Math.min(sky, 240); } return this; }
			@Override public VertexConsumer setUv3(float u, float w) { return this; }
			@Override public VertexConsumer setNormal(float x, float y, float z) { float l = (float) Math.sqrt(x * x + y * y + z * z); if (l > 1e-4f) { p[6] = x / l; p[7] = y / l; p[8] = z / l; } return this; }
			@Override public VertexConsumer setLineWidth(float w) { return this; }
		}
	}

	/** The pictures that faces wear: each goes over the line once, read back from the graphics card, so it does not matter how a mod has made it. What moves or is made by hand is looked at again. */
	private static final class Pictures {
		private record Key(Identifier at, Identifier piece) {} private static final class One { int number; GpuTexture seen; long at; boolean busy; int hash; }
		private static final Map<Key, One> all = new HashMap<>(); private static int count; private static int blank; private static final Map<Identifier, Map<Long, TextureAtlasSprite>> spots = new HashMap<>(); private static final Map<Identifier, Object> version = new HashMap<>();
		static int white() { if (blank == 0) { blank = ++count; Shadow.say('X', ByteBuffer.allocate(16).putInt(blank).putInt(1).putInt(1).putInt(-1).array()); } return blank; }
		private static GpuTexture texture(Identifier at) { return Minecraft.getInstance().getTextureManager().getTexture(at) instanceof TextureHandle h && h.textureView() != null ? h.textureView().texture() : null; }
		private static final Map<Identifier, TextureAtlas> sheets = new HashMap<>(); private static TextureAtlas sheet(Identifier at) { if (sheets.isEmpty()) Minecraft.getInstance().getAtlasManager().forEach((name, a) -> sheets.put(a.location(), a)); return sheets.get(at); }
		static boolean atlas(Identifier at) { return sheet(at) != null; }
		static TextureAtlasSprite at(Identifier sheet, float u, float v) { TextureAtlas a = sheet(sheet); if (a == null) return null; var by = ((SpritesDoor) a).mcunreal$sprites(); if (version.put(sheet, by) != by) spots.remove(sheet); return spots.computeIfAbsent(sheet, x -> new HashMap<>()).computeIfAbsent((long) (u * 65536) << 32 | (long) (v * 65536), x -> { for (var s : by) if (u >= s.getU0() && u <= s.getU1() && v >= s.getV0() && v <= s.getV1()) return s; return null; }); }
		static int of(Identifier sheet, TextureAtlasSprite s) { return get(new Key(sheet, s.contents().name()), texture(sheet), s.getX(), s.getY(), s.contents().width(), s.contents().height(), s.isAnimated() ? 100_000_000L : Long.MAX_VALUE); }
		static int of(Identifier at) { GpuTexture t = texture(at); return get(new Key(at, null), t, 0, 0, t == null ? 0 : t.getWidth(0), t == null ? 0 : t.getHeight(0), at.getPath().startsWith("textures/") ? Long.MAX_VALUE : 1_000_000_000L); }
		private static int get(Key k, GpuTexture t, int x, int y, int w, int h, long again) {
			One o = all.computeIfAbsent(k, q -> new One()); if (o.number == 0) o.number = ++count; long now = System.nanoTime(); if (t == null || w <= 0 || h <= 0 || o.busy || o.seen == t && (again == Long.MAX_VALUE || now - o.at < again)) return o.number; o.busy = true; o.at = now; o.seen = t; boolean one = t.getFormat().toString().contains("R8_") || t.getFormat().toString().equals("RED8"); int deep = one ? 1 : 4;
			try {
				GpuBuffer b = RenderSystem.getDevice().createBuffer(() -> "MCUnreal texture", GpuBuffer.USAGE_MAP_READ | GpuBuffer.USAGE_COPY_DST, (long) w * h * deep); RenderSystem.getDevice().createCommandEncoder().copyTextureToBuffer(t, b, 0, 0, x, y, w, h);
				RenderSystem.queueFencedTask(() -> { o.busy = false; try (var seen = b.map(true, false)) { ByteBuffer px = seen.data(), m = ByteBuffer.allocate(12 + w * h * 4); m.putInt(o.number).putInt(w).putInt(h); if (one) for (int i = 0; i < w * h; ++i) m.putInt(px.get(px.position() + i) << 24 | 0xFFFFFF); else m.put(px.slice(px.position(), w * h * 4)); byte[] out = m.array(); if (one) for (int i = 12; i < out.length; i += 4) { byte a = out[i]; out[i] = out[i + 1] = out[i + 2] = -1; out[i + 3] = a; } int hash = Arrays.hashCode(out); if (hash != o.hash) { o.hash = hash; Shadow.say('X', out); } } finally { b.close(); } });
			} catch (RuntimeException e) { o.busy = false; if (wrong++ < 5) Shadow.LOGGER.warn("The picture {} cannot be read", k, e); } return o.number;
		}
	}
}
