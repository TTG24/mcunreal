import java.io.*;
import java.lang.reflect.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.*;
import net.minecraft.client.model.geom.EntityModelSet;
import net.minecraft.client.renderer.item.*;
import net.minecraft.client.renderer.texture.*;
import net.minecraft.client.resources.model.*;
import net.minecraft.client.resources.model.cuboid.ItemTransform;
import net.minecraft.client.resources.model.geometry.*;
import net.minecraft.client.resources.model.sprite.MaterialBaker;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.data.AtlasIds;
import net.minecraft.network.chat.Component;
import net.minecraft.resources.Identifier;
import net.minecraft.server.Bootstrap;
import net.minecraft.server.packs.*;
import net.minecraft.server.packs.repository.*;
import net.minecraft.server.packs.resources.*;
import net.minecraft.world.item.*;

/** Item models of every item's default stack in every display context, baked and resolved by the 26.4 client itself. Little endian, read by World/MCItemModels.cpp:
 *  'MCI1' | i32 nSprites { u8 len, name } | i32 nQuadLists { u16 n { u8 dir, i8 tint, u8 emission, u8 translucent, u8 shade, u16 sprite, f32 pos[12], f32 uv[8] } }
 *  | i32 nItems { u8 len, name, u8 nContexts { u8 blockLight, u8 nLayers { i32 quadList (-1 special), u8 len, special class, u8 foil, u8 hasTransform, f32 rot[3], trans[3], scale[3], f32 local[16] column-major, u8 nTints, i32 argb[] } } } */
public class DumpItems {
	static final class Out { ByteArrayOutputStream b = new ByteArrayOutputStream();
		Out u8(int v) { b.write(v); return this; } Out u16(int v) { return u8(v).u8(v >> 8); } Out i32(int v) { return u16(v).u16(v >> 16); } Out f(float v) { return i32(Float.floatToIntBits(v)); } Out s(String s) { byte[] n = s.getBytes(StandardCharsets.UTF_8); u8(n.length); b.writeBytes(n); return this; } }
	static final Map<String, Integer> sprites = new LinkedHashMap<>(), lists = new LinkedHashMap<>(); static final List<byte[]> listBytes = new ArrayList<>();
	static Object get(Object o, String n) throws Exception { Field f = o.getClass().getDeclaredField(n); f.setAccessible(true); return f.get(o); }
	static int quads(List<BakedQuad> l) {
		Out o = new Out(); o.u16(l.size());
		for (BakedQuad q : l) {
			var m = q.materialInfo(); o.u8(q.direction().get3DDataValue()).u8(m.tintIndex()).u8(m.lightEmission()).u8(m.itemRenderType().hasBlending() ? 1 : 0).u8(m.shadeDirectionOverride() == null ? 255 : m.shadeDirectionOverride().get3DDataValue()).u16(sprites.computeIfAbsent(m.sprite().contents().name().getPath(), k -> sprites.size()));
			for (int i = 0; i < 4; i++) o.f(q.position(i).x()).f(q.position(i).y()).f(q.position(i).z());
			for (int i = 0; i < 4; i++) { long uv = q.packedUV(i); o.f(net.minecraft.client.model.geom.builders.UVPair.unpackU(uv)).f(net.minecraft.client.model.geom.builders.UVPair.unpackV(uv)); }
		}
		byte[] b = o.b.toByteArray(); return lists.computeIfAbsent(Base64.getEncoder().encodeToString(b), k -> { listBytes.add(b); return listBytes.size() - 1; });
	}
	static final List<String> VARIANTS = List.of("bow", "crossbow", "trident", "shield", "brush", "fishing_rod", "elytra", "spyglass", "goat_horn", "compass", "recovery_compass", "clock");
	static void leaves(Object m, String path, List<Object> out) throws Exception { // branches of condition, range_dispatch and select, depth first
		String c = m.getClass().getName(); if (!c.contains("ConditionalItemModel") && !c.contains("RangeSelectItemModel") && !c.contains("SelectItemModel")) { System.out.println("  " + path + " = @" + out.size() + " " + m.toString().replaceAll("\\s+", " ").substring(0, Math.min(110, m.toString().length()))); out.add(m); return; }
		int from = out.size(); branch(m, path, out);
		Method tr = null; for (Method x : m.getClass().getDeclaredMethods()) if (x.getName().equals("transformation")) tr = x;
		if (tr != null) { tr.setAccessible(true); if (((Optional<?>) tr.invoke(m)).isPresent()) for (int i = from; i < out.size(); i++) { // keep the branch's own transformation
			var q = (ConditionalItemModel.Unbaked) m; var l = (ItemModel.Unbaked) out.get(i); out.set(i, new ConditionalItemModel.Unbaked(q.transformation(), q.property(), l, l)); System.out.println("  " + path + " @" + i + " keeps " + q.transformation().get()); } }
	}
	static void branch(Object m, String path, List<Object> out) throws Exception {
		for (RecordComponent r : m.getClass().getRecordComponents()) { r.getAccessor().setAccessible(true); value(r.getAccessor().invoke(m), path + "." + r.getName(), out); }
	}
	static void value(Object v, String path, List<Object> out) throws Exception {
		if (v instanceof ItemModel.Unbaked) leaves(v, path, out); else if (v instanceof Optional<?> o) { if (o.isPresent()) value(o.get(), path, out); } else if (v instanceof Collection<?> l) { for (Object x : l) value(x, path, out); }
		else if (v instanceof Record && v.getClass().getName().contains("SelectItemModel")) branch(v, path + (v.toString().contains("threshold") ? v.toString().replaceAll(".*threshold=([-0-9.E]+).*", "[$1]") : ""), out);
	}
	/** Items whose model depends on a component: armour trims, the block state of bee nests, lights and copper golem statues, dyed wolf armour. Own entries "iron_helmet@=quartz", "bee_nest@=5", "wolf_armor@=dyed". */
	static final Map<String, String> CASES = new LinkedHashMap<>(); // model path -> item@=value
	static void cases(Map<Identifier, ClientItem> all) {
		for (Item it : BuiltInRegistries.ITEM) {
			String n = BuiltInRegistries.ITEM.getKey(it).getPath(); ClientItem c = all.get(Identifier.withDefaultNamespace(n)); if (c == null) continue; Map<String, ItemModel.Unbaked> found = new LinkedHashMap<>();
			if (c.model() instanceof SelectItemModel.Unbaked u && (u.unbakedSwitch().property() instanceof net.minecraft.client.renderer.item.properties.select.TrimMaterialProperty || u.unbakedSwitch().property() instanceof net.minecraft.client.renderer.item.properties.select.ItemBlockState)) {
				for (SelectItemModel.SwitchCase<?> s : u.unbakedSwitch().cases()) for (Object v : s.values()) found.put(v instanceof net.minecraft.resources.ResourceKey<?> k ? k.identifier().getPath() : v.toString(), u.transformation().isEmpty() ? s.model() : new SelectItemModel.Unbaked(u.transformation(), new SelectItemModel.UnbakedSwitch(u.unbakedSwitch().property(), List.of()), Optional.of(s.model()))); // keeps the transformation of the whole model
			}
			if (n.equals("wolf_armor") && c.model() instanceof ConditionalItemModel.Unbaked u && u.property() instanceof net.minecraft.client.renderer.item.properties.conditional.HasComponent) found.put("dyed", u.onTrue());
			for (var e : found.entrySet()) { String p = "v/" + n + "/c_" + e.getKey(); all.put(Identifier.withDefaultNamespace(p), new ClientItem(e.getValue(), ClientItem.Properties.DEFAULT)); CASES.put(p, n + "@=" + e.getKey()); }
		}
		System.out.println("component cases " + CASES.size() + " " + CASES.values().stream().filter(x -> !x.contains("_boots") && !x.contains("_helmet") && !x.contains("_chestplate") && !x.contains("_leggings")).toList());
	}
	public static void main(String[] a) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion(); Bootstrap.bootStrap(); net.minecraft.client.ClientBootstrap.bootstrap();
		for (String n : List.of("grass", "foliage", "dry_foliage")) { // the client loads these with its resources; item tints ask for them
			var im = javax.imageio.ImageIO.read(DumpItems.class.getResourceAsStream("/assets/minecraft/textures/colormap/" + n + ".png")); int[] px = im.getRGB(0, 0, 256, 256, null, 0, 256);
			switch (n) { case "grass" -> net.minecraft.world.level.GrassColor.init(px); case "foliage" -> net.minecraft.world.level.FoliageColor.init(px); default -> net.minecraft.world.level.DryFoliageColor.init(px); }
		}
		var lookup = net.minecraft.data.registries.VanillaRegistries.createReloadableLookup(net.minecraft.data.registries.VanillaRegistries.createWorldLookup());
		BuiltInRegistries.DATA_COMPONENT_INITIALIZERS.build(lookup).forEach(p -> p.apply());
		var info = new PackLocationInfo("vanilla", Component.literal("vanilla"), PackSource.BUILT_IN, Optional.empty());
		ResourceManager rm = new VanillaPackResourcesBuilder().exposeNamespace("minecraft").pushJarResources().build(info).asResourceManager(); Executor ex = Runnable::run;
		var block = DumpModels.atlas(rm, AtlasIds.BLOCKS); var item = DumpModels.atlas(rm, AtlasIds.ITEMS);
		Method load = ModelManager.class.getDeclaredMethod("loadBlockModels", ResourceManager.class, Executor.class); load.setAccessible(true);
		var unbaked = ((CompletableFuture<Map<Identifier, UnbakedModel>>) load.invoke(null, rm, ex)).join(); var states = BlockStateModelLoader.loadBlockStates(rm, ex).join(); var clients = ClientItemInfoLoader.scheduleLoad(rm, ex).join();
		Method disc = null; for (Method m : ModelManager.class.getDeclaredMethods()) if (m.getName().equals("discoverModelDependencies")) disc = m; disc.setAccessible(true);
		Map<Identifier, ClientItem> all = new HashMap<>(clients.contents()); // every branch of the items whose model depends on how they are used, as own entries "bow@0", ...
		for (String v : VARIANTS) { List<Object> l = new ArrayList<>(); leaves(all.get(Identifier.withDefaultNamespace(v)).model(), v, l); for (int i = 0; i < l.size(); i++) all.put(Identifier.withDefaultNamespace("v/" + v + "/" + i), new ClientItem((ItemModel.Unbaked) l.get(i), ClientItem.Properties.DEFAULT)); }
		cases(all);
		Object resolved = disc.invoke(null, unbaked, states, clients); Method mm = resolved.getClass().getDeclaredMethod("models"), mi = resolved.getClass().getDeclaredMethod("missing"); mm.setAccessible(true); mi.setAccessible(true);
		var result = new ModelBakery(EntityModelSet.vanilla(), null, null, Map.of(), all, (Map<Identifier, ResolvedModel>) mm.invoke(resolved), (ResolvedModel) mi.invoke(resolved)).bakeModels(new MaterialBaker(block, item), ex).join();
		System.out.println("client items " + clients.contents().size() + ", baked " + result.itemStackModels().size());
		Out items = new Out(); int n = 0, special = 0; Map<String, Integer> failed = new TreeMap<>(), specials = new TreeMap<>();
		List<Object[]> todo = new ArrayList<>(); for (Item it : BuiltInRegistries.ITEM) todo.add(new Object[] { it, new ItemStack(it).get(net.minecraft.core.component.DataComponents.ITEM_MODEL), BuiltInRegistries.ITEM.getKey(it).getPath() });
		for (String v : VARIANTS) for (int i = 0; all.containsKey(Identifier.withDefaultNamespace("v/" + v + "/" + i)); i++) todo.add(new Object[] { BuiltInRegistries.ITEM.getValue(Identifier.withDefaultNamespace(v)), Identifier.withDefaultNamespace("v/" + v + "/" + i), v + "@" + i });
		for (var c : CASES.entrySet()) todo.add(new Object[] { BuiltInRegistries.ITEM.getValue(Identifier.withDefaultNamespace(c.getValue().substring(0, c.getValue().indexOf('@')))), Identifier.withDefaultNamespace(c.getKey()), c.getValue() });
		for (Object[] e : todo) {
			Item it = (Item) e[0]; n++; ItemStack st = new ItemStack(it); Identifier id = (Identifier) e[1]; ItemModel model = id == null ? null : result.itemStackModels().get(id);
			items.s((String) e[2]).u8(ItemDisplayContext.values().length);
			for (ItemDisplayContext c : ItemDisplayContext.values()) {
				ItemStackRenderState rs = new ItemStackRenderState(); Field dc = ItemStackRenderState.class.getDeclaredField("displayContext"); dc.setAccessible(true); dc.set(rs, c);
				if (model != null && it != Items.AIR) try { model.update(rs, st, null, c, null, null, 0); } catch (Throwable t) { failed.merge(BuiltInRegistries.ITEM.getKey(it).getPath() + ": " + t, 1, Integer::sum); }
				int count = (Integer) get(rs, "activeLayerCount"); Object[] layers = (Object[]) get(rs, "layers"); items.u8(count > 0 && rs.usesBlockLight() ? 1 : 0).u8(count);
				for (int i = 0; i < count; i++) {
					Object l = layers[i]; Object sp = get(l, "specialRenderer"); String name = sp == null ? "" : sp.getClass().getSimpleName(); if (sp != null) { special++; specials.merge(name, 1, Integer::sum); }
					items.i32(sp != null ? -1 : quads(((ItemQuads) get(l, "quads")).all())).s(name).u8(((Enum<?>) get(l, "foilType")).ordinal());
					ItemTransform t = (ItemTransform) get(l, "itemTransform"); items.u8(t == ItemTransform.NO_TRANSFORM ? 0 : 1);
					for (var v : List.of(t.rotation(), t.translation(), t.scale())) items.f(v.x()).f(v.y()).f(v.z());
					float[] m = new float[16]; ((org.joml.Matrix4f) get(l, "localTransform")).get(m); for (float v : m) items.f(v);
					var tints = (it.unimi.dsi.fastutil.ints.IntList) get(l, "tintLayers"); items.u8(tints == null ? 0 : tints.size()); if (tints != null) for (int v : tints.toIntArray()) items.i32(v);
				}
			}
		}
		Out o = new Out(); o.b.writeBytes("MCI1".getBytes(StandardCharsets.US_ASCII)); o.i32(sprites.size()); for (String s : sprites.keySet()) o.s(s); o.i32(listBytes.size()); for (byte[] b : listBytes) o.b.writeBytes(b); o.i32(n); o.b.writeBytes(items.b.toByteArray());
		Files.write(Path.of(a[0]), o.b.toByteArray()); System.out.println("items " + n + ", quad lists " + listBytes.size() + ", sprites " + sprites.size() + ", special layers " + special + " " + specials + ", bytes " + o.b.size()); System.out.println("contexts " + Arrays.toString(ItemDisplayContext.values())); failed.forEach((k, v) -> System.out.println("FAILED " + k)); System.exit(0);
	}
}
