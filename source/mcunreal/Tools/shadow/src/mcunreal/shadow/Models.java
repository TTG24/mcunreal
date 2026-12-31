package mcunreal.shadow;

import com.google.gson.*;
import com.mojang.blaze3d.platform.NativeImage;
import com.mojang.blaze3d.vertex.PoseStack;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import mcunreal.shadow.door.*;
import net.minecraft.client.Minecraft;
import net.minecraft.client.model.geom.builders.UVPair;
import net.minecraft.client.renderer.SubmitNodeStorage;
import net.minecraft.client.renderer.block.dispatch.*;
import net.minecraft.client.renderer.chunk.ChunkSectionLayer;
import net.minecraft.client.renderer.item.ItemStackRenderState;
import net.minecraft.client.renderer.texture.*;
import net.minecraft.client.resources.model.geometry.BakedQuad;
import net.minecraft.core.Direction;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.resources.Identifier;
import net.minecraft.util.RandomSource;
import net.minecraft.world.item.*;
import net.minecraft.world.level.block.Block;
import net.minecraft.world.level.block.state.BlockState;

/**
 * Blocks and items whose model MCUnreal cannot read by itself: a mod or its loader builds it (shapes from other programs, put together from several, filled buckets, made in code). Minecraft has finished them here; their faces go over the line once.
 */
final class Models {
	private Models() {}
	private static final Set<String> KNOWN = Set.of("model", "composite", "condition", "range_dispatch", "select", "empty", "bundle/selected_item"); private static final Map<Identifier, Boolean> strange = new HashMap<>(); private static boolean told;

	// ---- which ones?
	private static JsonElement file(Identifier at) { try (var in = Minecraft.getInstance().getResourceManager().open(at)) { return JsonParser.parseReader(new InputStreamReader(in, StandardCharsets.UTF_8)); } catch (IOException | RuntimeException e) { return null; } }
	private static boolean model(String name) { Identifier id = Identifier.tryParse(name); if (id == null || name.startsWith("minecraft:builtin/")) return false; Boolean known = strange.get(id); if (known != null) return known; strange.put(id, false); JsonElement e = file(id.withPath(p -> "models/" + p + ".json")); boolean s = e != null && e.isJsonObject() && (e.getAsJsonObject().has("loader") || e.getAsJsonObject().get("parent") instanceof JsonPrimitive q && model(q.getAsString())); strange.put(id, s); return s; }
	private static boolean any(JsonElement e, boolean item) {
		if (e instanceof JsonArray a) { for (var x : a) if (any(x, item)) return true; return false; } if (!(e instanceof JsonObject o)) return false;
		for (var f : o.entrySet()) { if (f.getValue() instanceof JsonPrimitive p && p.isString()) { String v = p.getAsString(); if (f.getKey().equals("model") && model(v)) return true; if (f.getKey().equals("type") && (item ? o.has("model") || o.has("models") || o.has("on_true") || o.has("entries") || o.has("cases") || v.contains(":") && !v.startsWith("minecraft:") : true) && !(item && KNOWN.contains(v.replace("minecraft:", "")))) return true; } else if (!f.getKey().equals("tints") && !f.getKey().equals("when") && any(f.getValue(), item)) return true; } return false;
	}
	private static boolean ours(Object o) { return o == null || o.getClass().getName().startsWith("net.minecraft."); }

	// ---- the word
	private final ByteArrayOutputStream bytes = new ByteArrayOutputStream(), states = new ByteArrayOutputStream(), items = new ByteArrayOutputStream(); private final DataOutputStream models = new DataOutputStream(bytes), of = new DataOutputStream(states), things = new DataOutputStream(items); private int count, stateCount, itemCount; private final Map<List<BakedQuad>, Integer> had = new HashMap<>();
	private static void text(DataOutputStream d, String s) throws IOException { byte[] b = s.getBytes(StandardCharsets.UTF_8); d.writeShort(b.length); d.write(b); }
	private static void face(DataOutputStream d, int dir, int cull, int tint, int shade, int glow, boolean clear, float[] at, float[] uv, String picture) throws IOException { d.writeByte(dir); d.writeByte(cull); d.writeByte(tint); d.writeByte(shade); d.writeByte(glow); d.writeBoolean(clear); for (float f : at) d.writeFloat(f); for (float f : uv) d.writeFloat(f); text(d, picture); }
	private static void noPlaces(DataOutputStream d) throws IOException { d.writeBoolean(false); }

	private static final Set<String> worn = new HashSet<>();
	/** MCUnreal has Minecraft's own files and those of the mods. What comes from the loader, or has only a name and no file, goes along. */
	private static void wears(String name, TextureAtlasSprite sprite) {
		if (!worn.add(name)) return; var file = Minecraft.getInstance().getResourceManager().getResource(Identifier.parse(name).withPath(p -> "textures/" + p + ".png")); if (file.isPresent() && file.get().sourcePackId().equals("vanilla")) return;
		try { NativeImage image = sprite != null ? ((PixelsDoor) sprite.contents()).mcunreal$image() : null; boolean mine = image == null; if (mine) { if (file.isEmpty()) return; try (var in = file.get().open()) { image = NativeImage.read(in); } } int w = mine ? image.getWidth() : sprite.contents().width(), h = mine ? image.getHeight() : sprite.contents().height(); var o = new ByteArrayOutputStream(); var d = new DataOutputStream(o); text(d, name); d.writeInt(w); d.writeInt(h); for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) d.writeInt(image.getPixel(x, y)); if (mine) image.close(); Shadow.say('Y', o.toByteArray()); }
		catch (IOException | RuntimeException e) { Shadow.LOGGER.warn("The picture {} cannot be handed over: {}", name, e.toString()); }
	}

	private void block(Block b, RandomSource luck, boolean all) throws IOException {
		var set = Minecraft.getInstance().getModelManager().getBlockStateModelSet(); for (BlockState s : b.getStateDefinition().getPossibleStates()) {
			BlockStateModel m = set.get(s); if (m == null || m == set.missingModel()) continue; List<BlockStateModelPart> parts = new ArrayList<>(); luck.setSeed(42); m.collectParts(luck, parts); if (!all && ours(m) && parts.stream().allMatch(Models::ours)) continue; List<BakedQuad> quads = new ArrayList<>(); List<Integer> hides = new ArrayList<>(); boolean soft = false;
			for (var p : parts) { soft |= p.useAmbientOcclusion(); for (int i = -1; i < 6; ++i) for (BakedQuad q : p.getQuads(i < 0 ? null : Direction.values()[i])) { quads.add(q); hides.add(i); } } Integer n = had.get(quads);
			if (n == null) { had.put(quads, n = count++); models.writeByte(soft ? 1 : 0); models.writeInt(quads.size()); for (int i = 0; i < quads.size(); ++i) { BakedQuad q = quads.get(i); var info = q.materialInfo(); var sp = info.sprite(); float[] at = new float[12], uv = new float[8]; for (int k = 0; k < 4; ++k) { var p = q.position(k); at[k * 3] = p.x(); at[k * 3 + 1] = p.y(); at[k * 3 + 2] = p.z(); long u = q.packedUV(k); uv[k] = (UVPair.unpackU(u) - sp.getU0()) / (sp.getU1() - sp.getU0()); uv[k + 4] = (UVPair.unpackV(u) - sp.getV0()) / (sp.getV1() - sp.getV0()); } var side = info.shadeDirectionOverride(); face(models, q.direction().ordinal(), hides.get(i), info.tintIndex(), side == null ? -1 : side.ordinal(), info.lightEmission(), info.layer() == ChunkSectionLayer.TRANSLUCENT, at, uv, sp.contents().name().toString()); wears(sp.contents().name().toString(), sp); } noPlaces(models); }
			text(of, key(b, s)); of.writeInt(n); ++stateCount;
		}
	}
	private void item(Minecraft c, Item it) throws IOException {
		var stack = new ItemStack(it); var state = new ItemStackRenderState(); c.getItemModelResolver().updateForTopItem(state, stack, ItemDisplayContext.NONE, c.level, null, 0); if (state.isEmpty()) return; var g = new SubmitNodeStorage(); state.submit(new PoseStack(), g, 0xF000F0, OverlayTexture.NO_OVERLAY, 0);
		List<Integer> tints = new ArrayList<>(); var o = new ByteArrayOutputStream(); var d = new DataOutputStream(o); int[] faces = { 0 }; Shapes.each(c, g, (picture, sprite, clear, v) -> { try { wears(picture, sprite);
			float[] at = new float[12], uv = new float[8]; for (int k = 0; k < 4; ++k) { for (int a = 0; a < 3; ++a) at[k * 3 + a] = v[k][a] + 0.5f; uv[k] = v[k][3]; uv[k + 4] = v[k][4]; } int color = Float.floatToRawIntBits(v[0][5]), n = tints.indexOf(color); if (n < 0) { if (tints.size() > 100) n = 0; else { n = tints.size(); tints.add(color); } } var side = Direction.getApproximateNearest(v[0][6], v[0][7], v[0][8]); face(d, side.ordinal(), -1, n, -1, 0, clear, at, uv, picture); ++faces[0]; } catch (IOException e) { throw new UncheckedIOException(e); } }); if (faces[0] == 0) return;
		models.writeByte(state.usesBlockLight() ? 3 : 1); models.writeInt(faces[0]); models.write(o.toByteArray()); models.writeBoolean(true); for (ItemDisplayContext x : ItemDisplayContext.values()) { state.clear(); c.getItemModelResolver().updateForTopItem(state, stack, x, c.level, null, 0); var t = ((LayerDoor) (Object) state).mcunreal$layers()[0]; var how = ((PlaceDoor) (Object) t).mcunreal$place(); for (var p : new org.joml.Vector3fc[] { how.rotation(), how.translation(), how.scale() }) { models.writeFloat(p.x()); models.writeFloat(p.y()); models.writeFloat(p.z()); } }
		text(things, BuiltInRegistries.ITEM.getKey(it).toString()); things.writeInt(count++); things.writeInt(tints.size()); for (int t : tints) things.writeInt(t); ++itemCount;
	}
		// ---- colors and fluids
	private static final int NONE = 0, FIXED = 1, GRASS = 2, LEAVES = 3, DRY = 4, WATER = 5; private final ByteArrayOutputStream colorBytes = new ByteArrayOutputStream(), fluidBytes = new ByteArrayOutputStream(); private final DataOutputStream colors = new DataOutputStream(colorBytes), fluids = new DataOutputStream(fluidBytes); private int colorCount, fluidCount;
	/** A world that answers with a mark when it is asked for the color of a biome: so one sees which one a block wants. */
	private static final net.minecraft.client.renderer.block.BlockAndTintGetter MARKS = (net.minecraft.client.renderer.block.BlockAndTintGetter) java.lang.reflect.Proxy.newProxyInstance(Models.class.getClassLoader(), new Class<?>[] { net.minecraft.client.renderer.block.BlockAndTintGetter.class }, (me, what, with) -> { if (what.getName().equals("getBlockTint")) { Object of = with[1]; return of == net.minecraft.client.renderer.BiomeColors.GRASS_COLOR_RESOLVER ? 0xFF010203 : of == net.minecraft.client.renderer.BiomeColors.FOLIAGE_COLOR_RESOLVER ? 0xFF010204 : of == net.minecraft.client.renderer.BiomeColors.DRY_FOLIAGE_COLOR_RESOLVER ? 0xFF010205 : of == net.minecraft.client.renderer.BiomeColors.WATER_COLOR_RESOLVER ? 0xFF010206 : -1; } Object empty = net.minecraft.client.renderer.block.BlockAndTintGetter.EMPTY; try { return what.invoke(empty, with); } catch (java.lang.reflect.InvocationTargetException e) { throw e.getCause(); } });
	private static int[] color(net.minecraft.client.color.block.BlockTintSource from, BlockState s) { if (from == null) return new int[] { NONE, -1 }; int c; try { c = from.colorInWorld(s, MARKS, net.minecraft.core.BlockPos.ZERO); } catch (RuntimeException e) { c = from.color(s); } return switch (c | 0xFF000000) { case 0xFF010203 -> new int[] { GRASS, c }; case 0xFF010204 -> new int[] { LEAVES, c }; case 0xFF010205 -> new int[] { DRY, c }; case 0xFF010206 -> new int[] { WATER, c }; case -1 -> new int[] { NONE, c }; default -> new int[] { FIXED, c }; }; }
	private static void put(DataOutputStream d, int[] c) throws IOException { d.writeByte(c[0]); d.writeByte(c[1] >> 16); d.writeByte(c[1] >> 8); d.writeByte(c[1]); }
	private void dress(Minecraft c, Block b) throws IOException {
		for (BlockState s : b.getStateDefinition().getPossibleStates()) {
			try { var of = c.getBlockColors().getTintSources(s); int[] a = color(of.isEmpty() ? null : of.get(0), s), z = color(of.size() < 2 ? null : of.get(1), s); if (a[0] != NONE || z[0] != NONE) { text(colors, key(b, s)); put(colors, a); put(colors, z); ++colorCount; } } catch (RuntimeException e) { }
			var f = s.getFluidState(); if (f.isEmpty() || BuiltInRegistries.FLUID.getKey(f.getType()).getNamespace().equals("minecraft")) continue; try { var m = c.getModelManager().getFluidStateModelSet().get(f); var still = m.stillMaterial().sprite(); var flow = m.flowingMaterial().sprite(); String n = still.contents().name().toString(), w = flow.contents().name().toString(); wears(n, still); wears(w, flow); text(fluids, key(b, s)); text(fluids, n); text(fluids, w); put(fluids, color(m.tintSource(), s)); fluids.writeBoolean(m.layer() == ChunkSectionLayer.TRANSLUCENT); text(fluids, BuiltInRegistries.FLUID.getKey(f.getType()).getPath().replace("flowing_", "").replace("_flowing", "")); ++fluidCount; } catch (RuntimeException e) { }
		}
	}
	private static String key(Block b, BlockState s) { StringBuilder key = new StringBuilder(BuiltInRegistries.BLOCK.getKey(b).toString()).append('|'); var names = new TreeMap<String, String>(); s.getValues().forEach(v -> names.put(v.property().getName(), v.valueName())); return key.append(String.join(",", names.entrySet().stream().map(e -> e.getKey() + "=" + e.getValue()).toList())).toString(); }
	private void send() throws IOException { if (count + colorCount + fluidCount == 0) return; var all = new ByteArrayOutputStream(); var d = new DataOutputStream(all); d.writeInt(count); d.write(bytes.toByteArray()); d.writeInt(stateCount); d.write(states.toByteArray()); d.writeInt(itemCount); d.write(items.toByteArray()); d.writeInt(colorCount); d.write(colorBytes.toByteArray()); d.writeInt(fluidCount); d.write(fluidBytes.toByteArray()); Shadow.LOGGER.info("Models of mods for MCUnreal: {} for {} states and {} items, {} colors, {} fluids", count, stateCount, itemCount, colorCount, fluidCount); Shadow.say('N', all.toByteArray()); }

	/** Everything that needs it, as soon as the game is loaded. */
	static void blocks(Minecraft c) {
		Models m = new Models(); RandomSource luck = RandomSource.create(); try { for (Block b : BuiltInRegistries.BLOCK) { Identifier id = BuiltInRegistries.BLOCK.getKey(b); if (id.getNamespace().equals("minecraft")) continue; try { JsonElement says = file(id.withPath(p -> "blockstates/" + p + ".json")); m.dress(c, b); m.block(b, luck, says == null || any(says, false)); } catch (RuntimeException | LinkageError e) { Shadow.LOGGER.warn("The model of {} cannot be handed over: {}", id, e.toString()); } } m.send(); } catch (IOException e) { Shadow.LOGGER.warn("Models", e); }
	}
	/** Items need a world: what they are made of comes with it. */
	static void items(Minecraft c) {
		if (told) return; told = true; Models m = new Models(); try { for (Item it : BuiltInRegistries.ITEM) { Identifier id = BuiltInRegistries.ITEM.getKey(it); if (id.getNamespace().equals("minecraft")) continue; try { JsonElement says = file(id.withPath(p -> "items/" + p + ".json")); if (says == null || any(says, true) || !ours(c.getModelManager().getItemModel(id))) m.item(c, it); } catch (RuntimeException | LinkageError e) { Shadow.LOGGER.warn("The model of the item {} cannot be handed over: {}", id, e.toString()); } } m.send(); } catch (IOException e) { Shadow.LOGGER.warn("Models", e); }
	}
}
