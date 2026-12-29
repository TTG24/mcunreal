import java.io.*;
import java.lang.reflect.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.*;
import net.minecraft.client.color.block.*;
import net.minecraft.client.model.geom.EntityModelSet;
import net.minecraft.client.renderer.item.*;
import net.minecraft.client.resources.model.*;
import net.minecraft.client.resources.model.sprite.*;
import net.minecraft.core.*;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.data.AtlasIds;
import net.minecraft.network.chat.Component;
import net.minecraft.resources.Identifier;
import net.minecraft.server.Bootstrap;
import net.minecraft.server.packs.*;
import net.minecraft.server.packs.repository.*;
import net.minecraft.server.packs.resources.*;
import net.minecraft.world.item.*;
import net.minecraft.world.level.block.*;
import net.minecraft.world.level.block.state.BlockState;

/** Which texture, tint and dust colour the particles of every block state and item use, asked of the 26.4 client itself. Little endian, read by World/MCParticles.cpp:
 *  'MCT1' | i32 nSprites { u8 len, name } | i32 nStates { u16 sprite, u8 flags (1 terrain particles, 2 render shape invisible, 4 moving piston, 8 air), u8 tint (0 none, 1 constant, 2 grass, 3 foliage, 4 dry foliage, 5 water, 6 grass one below), u8 r, g, b, u8 dust r, g, b }
 *  | i32 nItems { u8 n { u16 sprite } } */
public class DumpParticles {
	static final Map<String, Integer> sprites = new LinkedHashMap<>();
	static int id(Object baked) throws Exception { if (baked == null) return 0xFFFF; Method m = baked.getClass().getMethod("sprite"); m.setAccessible(true); return sprites.computeIfAbsent(((net.minecraft.client.renderer.texture.TextureAtlasSprite) m.invoke(baked)).contents().name().getPath(), k -> sprites.size()); }
	public static void main(String[] a) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion(); Bootstrap.bootStrap(); net.minecraft.client.ClientBootstrap.bootstrap();
		for (String n : List.of("grass", "foliage", "dry_foliage")) { var im = javax.imageio.ImageIO.read(DumpParticles.class.getResourceAsStream("/assets/minecraft/textures/colormap/" + n + ".png")); int[] px = im.getRGB(0, 0, 256, 256, null, 0, 256);
			switch (n) { case "grass" -> net.minecraft.world.level.GrassColor.init(px); case "foliage" -> net.minecraft.world.level.FoliageColor.init(px); default -> net.minecraft.world.level.DryFoliageColor.init(px); } }
		var lookup = net.minecraft.data.registries.VanillaRegistries.createReloadableLookup(net.minecraft.data.registries.VanillaRegistries.createWorldLookup());
		BuiltInRegistries.DATA_COMPONENT_INITIALIZERS.build(lookup).forEach(p -> p.apply());
		var info = new PackLocationInfo("vanilla", Component.literal("vanilla"), PackSource.BUILT_IN, Optional.empty());
		ResourceManager rm = new VanillaPackResourcesBuilder().exposeNamespace("minecraft").pushJarResources().build(info).asResourceManager(); Executor ex = Runnable::run;
		var block = DumpModels.atlas(rm, AtlasIds.BLOCKS); var item = DumpModels.atlas(rm, AtlasIds.ITEMS);
		Method load = ModelManager.class.getDeclaredMethod("loadBlockModels", ResourceManager.class, Executor.class); load.setAccessible(true);
		var unbaked = ((CompletableFuture<Map<Identifier, UnbakedModel>>) load.invoke(null, rm, ex)).join(); var states = BlockStateModelLoader.loadBlockStates(rm, ex).join(); var clients = ClientItemInfoLoader.scheduleLoad(rm, ex).join();
		Method disc = null; for (Method m : ModelManager.class.getDeclaredMethods()) if (m.getName().equals("discoverModelDependencies")) disc = m; disc.setAccessible(true);
		Object resolved = disc.invoke(null, unbaked, states, clients); Method mm = resolved.getClass().getDeclaredMethod("models"), mi = resolved.getClass().getDeclaredMethod("missing"); mm.setAccessible(true); mi.setAccessible(true);
		var result = new ModelBakery(EntityModelSet.vanilla(), null, null, states.models(), clients.contents(), (Map<Identifier, ResolvedModel>) mm.invoke(resolved), (ResolvedModel) mi.invoke(resolved)).bakeModels(new MaterialBaker(block, item), ex).join();
		int[] marks = { 0x010203, 0x010204, 0x010205, 0x010206 }; BlockPos at = new BlockPos(0, 64, 0); int[] seenY = { 64 };
		var getter = (net.minecraft.client.renderer.block.BlockAndTintGetter) Proxy.newProxyInstance(DumpParticles.class.getClassLoader(), new Class<?>[] { net.minecraft.client.renderer.block.BlockAndTintGetter.class }, (p, m, x) -> {
			if (m.getReturnType() == int.class && x != null && x.length == 2 && x[0] instanceof BlockPos bp) { seenY[0] = bp.getY(); Object r = x[1]; var bc = net.minecraft.client.renderer.BiomeColors.class;
				for (Field f : bc.getDeclaredFields()) { f.setAccessible(true); if (Modifier.isStatic(f.getModifiers()) && f.get(null) == r) { String n = f.getName(); return marks[n.contains("DRY") ? 2 : n.contains("FOLIAGE") ? 1 : n.contains("GRASS") ? 0 : 3]; } } throw new IllegalStateException("resolver " + r); }
			if (m.getName().equals("getBlockState")) return Blocks.AIR.defaultBlockState(); if (m.getReturnType() == boolean.class) return false; if (m.getReturnType() == int.class) return 0; return null; });
		BlockColors colors = BlockColors.createDefault(); int max = -1; for (BlockState s : Block.BLOCK_STATE_REGISTRY) max = Math.max(max, Block.BLOCK_STATE_REGISTRY.getId(s)); byte[][] rows = new byte[max + 1][]; Map<Integer, Integer> kinds = new TreeMap<>();
		for (Block b : BuiltInRegistries.BLOCK) for (BlockState st : b.getStateDefinition().getPossibleStates()) {
			var bm = result.blockStateModels().get(st); if (bm == null) bm = result.missingModels().block(); Method pm = null; for (Method m : bm.getClass().getMethods()) if (m.getName().equals("particleMaterial") && m.getParameterCount() == 0) pm = m; pm.setAccessible(true);
			var src = colors.getTintSource(st, 0); int kind = 0, rgb = 0xFFFFFF; if (src != null) { seenY[0] = 64; int c = src.colorAsTerrainParticle(st, getter, at) & 0xFFFFFF; kind = 1; rgb = c; for (int i = 0; i < 4; i++) if (c == marks[i]) kind = i == 0 && seenY[0] == 63 ? 6 : i + 2; if (seenY[0] != 64 && kind != 6) System.out.println("offset tint " + st); }
			int dust; try { dust = b instanceof FallingBlock fb ? fb.getDustColor(st, getter, at) : src != null ? rgb : st.getMapColor(getter, at).col; } catch (Throwable t) { dust = 0; System.out.println("dust " + st + " " + t); }
			var o = new DumpModels.Out(); o.u16(id(pm.invoke(bm))).u8((st.shouldSpawnTerrainParticles() ? 1 : 0) | (st.getRenderShape() == RenderShape.INVISIBLE ? 2 : 0) | (st.is(Blocks.MOVING_PISTON) ? 4 : 0) | (st.isAir() ? 8 : 0)).u8(kind).u8(rgb >> 16).u8(rgb >> 8).u8(rgb).u8(dust >> 16).u8(dust >> 8).u8(dust);
			kinds.merge(kind, 1, Integer::sum); rows[Block.BLOCK_STATE_REGISTRY.getId(st)] = o.b.toByteArray();
		}
		var items = new DumpModels.Out(); int n = 0, none = 0; Set<Integer> multi = new TreeSet<>();
		for (Item it : BuiltInRegistries.ITEM) { n++; ItemStack st = new ItemStack(it); Identifier mid = st.get(net.minecraft.core.component.DataComponents.ITEM_MODEL); var model = mid == null ? null : result.itemStackModels().get(mid); var rs = new ItemStackRenderState(); Field dc = ItemStackRenderState.class.getDeclaredField("displayContext"); dc.setAccessible(true); dc.set(rs, ItemDisplayContext.GROUND);
			if (model != null && it != Items.AIR) try { model.update(rs, st, null, ItemDisplayContext.GROUND, null, null, 0); } catch (Throwable t) { System.out.println(it + " " + t); }
			Field fc = ItemStackRenderState.class.getDeclaredField("activeLayerCount"), fl = ItemStackRenderState.class.getDeclaredField("layers"); fc.setAccessible(true); fl.setAccessible(true); int c = fc.getInt(rs); Object[] ls = (Object[]) fl.get(rs); items.u8(c); multi.add(c); if (c == 0) none++;
			for (int i = 0; i < c; i++) { Field pf = ls[i].getClass().getDeclaredField("particleMaterial"); pf.setAccessible(true); items.u16(id(pf.get(ls[i]))); } }
		var o = new DumpModels.Out(); o.b.write("MCT1".getBytes(StandardCharsets.US_ASCII)); o.i32(sprites.size()); for (String s : sprites.keySet()) { byte[] k = s.getBytes(StandardCharsets.UTF_8); o.u8(k.length); o.b.write(k); }
		o.i32(rows.length); for (byte[] r : rows) o.b.write(r); o.i32(n); o.b.write(items.b.toByteArray()); Files.write(Path.of(a[0]), o.b.toByteArray());
		System.out.println("states " + rows.length + " tint kinds " + kinds + ", items " + n + " (" + none + " without), layers " + multi + ", sprites " + sprites.size() + ", bytes " + o.b.size()); System.exit(0);
	}
}
