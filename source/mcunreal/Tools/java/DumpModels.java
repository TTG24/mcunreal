import java.io.*;
import java.lang.reflect.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.concurrent.*;
import net.minecraft.client.model.geom.EntityModelSet;
import net.minecraft.client.renderer.block.dispatch.*;
import net.minecraft.client.renderer.block.dispatch.multipart.MultiPartModel;
import net.minecraft.client.renderer.texture.*;
import net.minecraft.client.renderer.texture.atlas.*;
import net.minecraft.client.resources.model.*;
import net.minecraft.client.resources.model.geometry.BakedQuad;
import net.minecraft.client.resources.model.sprite.*;
import net.minecraft.core.*;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.data.AtlasIds;
import net.minecraft.resources.Identifier;
import net.minecraft.server.Bootstrap;
import net.minecraft.server.packs.*;
import net.minecraft.server.packs.metadata.pack.PackMetadataSection;
import net.minecraft.server.packs.repository.*;
import net.minecraft.server.packs.resources.*;
import net.minecraft.network.chat.Component;
import net.minecraft.util.random.*;
import net.minecraft.world.level.EmptyBlockGetter;
import net.minecraft.world.level.block.*;
import net.minecraft.world.level.block.state.BlockState;
import net.minecraft.world.level.block.state.properties.*;
import net.minecraft.world.phys.shapes.*;

/** Bakes every block model with the 26.4 client's own code and dumps the quads plus what the block renderer asks of each state.
 *  Output (little endian), read by World/MCModels.cpp:
 *  'MCM1' | i32 nSprites { u8 len, name } | i32 nParts { u8 ao, u16 nQuads { i8 cull, u8 dir, i8 tint, i8 shadeDir, u8 emission, u8 layer, u16 sprite, f32 pos[12], f32 uv[8] } }
 *  | i32 nModels { u8 multipart, u8 nGroups { u16 nEntries { i32 part, u16 weight } } }
 *  | i32 nShapes, ceil(n*n/8) bytes: joinIsNotEmpty(row, column, ONLY_FIRST); shape 0 = empty, 1 = full block
 *  | i32 nStates { i32 model, u8 flags, u8 lightEmission, f32 shadeBrightness, u16 occlusion[6], i8 seedOffset[3], u8 offsetType, f32 maxH, f32 maxV, u8 skip, u8 connect, u16 block, {u8 kind, u8 r, u8 g, u8 b} tint[2],
 *      u8 fluid (0 none, 1 water, 2 lava), u8 amount, u8 falling, u8 cover[6] } */
// cover[f] = how high (1/16) a fluid beside face f is hidden by it; flags: 1 full collision, 2 emissive, 4 light permeable, 8 solid render, 16 air, 32 solid, 64 water overlay side, 128 blocks fluid flow
public class DumpModels {
	static final ByteArrayOutputStream bytes = new ByteArrayOutputStream();
	static final class Out { ByteArrayOutputStream b = new ByteArrayOutputStream();
		Out u8(int v) { b.write(v); return this; } Out u16(int v) { return u8(v).u8(v >> 8); } Out i32(int v) { return u16(v).u16(v >> 16); } Out f(float v) { return i32(Float.floatToIntBits(v)); } }
	static final Map<String, Integer> sprites = new LinkedHashMap<>();
	static final Map<BlockStateModelPart, Integer> partIds = new IdentityHashMap<>(); static final Map<String, Integer> partKeys = new HashMap<>(); static final List<byte[]> parts = new ArrayList<>();
	static final Map<String, Integer> modelKeys = new LinkedHashMap<>(); static final List<byte[]> models = new ArrayList<>();

	static Field field(Class<?> c, String n) throws Exception { Field f = c.getDeclaredField(n); f.setAccessible(true); return f; }
	static int part(BlockStateModelPart p) {
		Integer id = partIds.get(p); if (id != null) return id;
		Out o = new Out(); List<Direction> dirs = new ArrayList<>(Arrays.asList(Direction.values())); dirs.add(null); int n = 0;
		for (Direction d : dirs) n += p.getQuads(d).size();
		o.u8(p.useAmbientOcclusion() ? 1 : 0).u16(n);
		for (Direction d : dirs) for (BakedQuad q : p.getQuads(d)) {
			var m = q.materialInfo(); String s = m.sprite().contents().name().getPath();
			o.u8(d == null ? -1 : d.get3DDataValue()).u8(q.direction().get3DDataValue()).u8(m.tintIndex()).u8(m.shadeDirectionOverride() == null ? -1 : m.shadeDirectionOverride().get3DDataValue()).u8(m.lightEmission()).u8(m.layer().ordinal());
			o.u16(sprites.computeIfAbsent(s, k -> sprites.size()));
			for (int i = 0; i < 4; i++) o.f(q.position(i).x()).f(q.position(i).y()).f(q.position(i).z());
			for (int i = 0; i < 4; i++) { long uv = q.packedUV(i); o.f(net.minecraft.client.model.geom.builders.UVPair.unpackU(uv)).f(net.minecraft.client.model.geom.builders.UVPair.unpackV(uv)); }
		}
		String key = Base64.getEncoder().encodeToString(o.b.toByteArray());
		id = partKeys.computeIfAbsent(key, k -> { parts.add(o.b.toByteArray()); return parts.size() - 1; });
		partIds.put(p, id); return id;
	}
	static void group(BlockStateModel m, Out o) throws Exception {
		if (m instanceof WeightedVariants w) {
			WeightedList<BlockStateModel> l = (WeightedList<BlockStateModel>) field(WeightedVariants.class, "list").get(w); o.u16(l.unwrap().size());
			for (Weighted<BlockStateModel> e : l.unwrap()) o.i32(part((BlockStateModelPart) field(SingleVariant.class, "model").get(e.value()))).u16(e.weight());
		} else o.u16(1).i32(part((BlockStateModelPart) field(SingleVariant.class, "model").get(m))).u16(1);
	}
	static int model(BlockStateModel m, BlockState st) throws Exception {
		Out o = new Out();
		if (m instanceof MultiPartModel mp) {
			Object shared = field(MultiPartModel.class, "shared").get(mp); Method sel = shared.getClass().getDeclaredMethod("selectModels", BlockState.class); sel.setAccessible(true);
			List<BlockStateModel> l = (List<BlockStateModel>) sel.invoke(shared, st); o.u8(1).u8(l.size()); for (BlockStateModel g : l) group(g, o);
		} else { o.u8(0).u8(1); group(m, o); }
		String key = Base64.getEncoder().encodeToString(o.b.toByteArray());
		return modelKeys.computeIfAbsent(key, k -> { models.add(o.b.toByteArray()); return models.size() - 1; });
	}
	static TextureAtlasSprite sprite(Constructor<TextureAtlasSprite> c, SpriteContents s) { try { return c.newInstance(TextureAtlas.LOCATION_BLOCKS, s, s.width(), s.height(), 0, 0, 0); } catch (Exception e) { throw new RuntimeException(e); } }
	static SpriteLoader.Preparations atlas(ResourceManager rm, Identifier id) throws Exception {
		Constructor<TextureAtlasSprite> c = (Constructor<TextureAtlasSprite>) TextureAtlasSprite.class.getDeclaredConstructors()[0]; c.setAccessible(true);
		SpriteResourceLoader loader = SpriteResourceLoader.create(Set.of()); Map<Identifier, TextureAtlasSprite> m = new HashMap<>();
		for (SpriteSource.Loader l : SpriteSourceList.load(rm, id).list(rm)) { SpriteContents s = l.get(loader); if (s != null) m.put(s.name(), sprite(c, s)); }
		TextureAtlasSprite missing = m.computeIfAbsent(MissingTextureAtlasSprite.getLocation(), k -> sprite(c, MissingTextureAtlasSprite.create()));
		return new SpriteLoader.Preparations(16, 16, 0, missing, m, CompletableFuture.completedFuture(null));
	}
	static final Map<VoxelShape, Integer> shapeIds = new LinkedHashMap<>(); static final List<VoxelShape> shapes = new ArrayList<>(); static final Map<String, Integer> shapeKeys = new HashMap<>();
	static int shape(VoxelShape s) {
		if (s == Shapes.empty()) return 0; if (s == Shapes.block()) return 1;
		return shapeKeys.computeIfAbsent(s.toAabbs().toString(), k -> { shapes.add(s); return shapes.size() - 1; });
	}
	static int[] tint(String b, BlockState st, int layer) { // BlockColors.createDefault: 1 constant, 2 grass, 3 foliage, 4 dry foliage, 5 water, 6 grass one below
		int rgb = 0, kind = 0; boolean l0 = layer == 0;
		switch (b) {
			case "large_fern", "tall_grass" -> { if (l0) kind = st.getValue(DoublePlantBlock.HALF) == DoubleBlockHalf.UPPER ? 6 : 2; }
			case "fern", "short_grass", "potted_fern", "bush", "grass_block", "sugar_cane" -> { if (l0) kind = 2; }
			case "pink_petals", "wildflowers" -> { if (!l0) kind = 2; }
			case "spruce_leaves" -> { if (l0) { kind = 1; rgb = -10380959; } } case "birch_leaves" -> { if (l0) { kind = 1; rgb = -8345771; } }
			case "oak_leaves", "jungle_leaves", "acacia_leaves", "dark_oak_leaves", "vine", "mangrove_leaves" -> { if (l0) kind = 3; }
			case "leaf_litter" -> { if (l0) kind = 4; } case "water_cauldron" -> { if (l0) kind = 5; }
			case "redstone_wire" -> { if (l0) { kind = 1; rgb = RedStoneWireColor(st.getValue(RedstoneWireBlock.POWER)); } }
			case "attached_melon_stem", "attached_pumpkin_stem" -> { if (l0) { kind = 1; rgb = -2046180; } }
			case "melon_stem", "pumpkin_stem" -> { if (l0) { int a = st.getValue(StemBlock.AGE); kind = 1; rgb = a * 32 << 16 | (255 - a * 8) << 8 | a * 4; } }
			case "lily_pad" -> { if (l0) { kind = 1; rgb = -14647248; } }
		}
		return new int[]{kind, rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255};
	}
	static int RedStoneWireColor(int p) { return RedstoneWireBlock.getColorForPower(p); }

	public static void main(String[] a) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion(); Bootstrap.bootStrap(); net.minecraft.client.ClientBootstrap.bootstrap();
		var info = new PackLocationInfo("vanilla", Component.literal("vanilla"), PackSource.BUILT_IN, Optional.empty());
		var pack = new VanillaPackResourcesBuilder().exposeNamespace("minecraft").pushJarResources().build(info);
		ResourceManager rm = pack.asResourceManager();
		Executor ex = Runnable::run;
		var block = atlas(rm, AtlasIds.BLOCKS); var item = new SpriteLoader.Preparations(16, 16, 0, block.missing(), Map.of(), CompletableFuture.completedFuture(null));
		System.out.println("sprites in blocks atlas: " + block.regions().size());
		Method load = ModelManager.class.getDeclaredMethod("loadBlockModels", ResourceManager.class, Executor.class); load.setAccessible(true);
		var unbaked = ((CompletableFuture<Map<Identifier, UnbakedModel>>) load.invoke(null, rm, ex)).join();
		var states = BlockStateModelLoader.loadBlockStates(rm, ex).join();
		Method disc = null; for (Method m : ModelManager.class.getDeclaredMethods()) if (m.getName().equals("discoverModelDependencies")) disc = m; disc.setAccessible(true);
		Object resolved = disc.invoke(null, unbaked, states, new ClientItemInfoLoader.LoadedClientInfos(Map.of()));
		Method mm = resolved.getClass().getDeclaredMethod("models"), mi = resolved.getClass().getDeclaredMethod("missing"); mm.setAccessible(true); mi.setAccessible(true);
		var bakery = new ModelBakery(EntityModelSet.EMPTY, null, null, states.models(), Map.of(), (Map<Identifier, ResolvedModel>) mm.invoke(resolved), (ResolvedModel) mi.invoke(resolved));
		var result = bakery.bakeModels(new MaterialBaker(block, item), ex).join();
		System.out.println("baked state models: " + result.blockStateModels().size());

		shapes.add(Shapes.empty()); shapes.add(Shapes.block());
		Method maxH = net.minecraft.world.level.block.state.BlockBehaviour.class.getDeclaredMethod("getMaxHorizontalOffset"), maxV = net.minecraft.world.level.block.state.BlockBehaviour.class.getDeclaredMethod("getMaxVerticalOffset"); maxH.setAccessible(true); maxV.setAccessible(true);
		Set<String> bars = DumpTags.tag("bars"), ice = DumpTags.tag("face_occluding_ice_blocks"), flow = DumpTags.tag("blocks_fluid_flow");
		Map<String, Integer> covers = new HashMap<>();
		BooleanProperty[] conn = { BlockStateProperties.NORTH, BlockStateProperties.SOUTH, BlockStateProperties.WEST, BlockStateProperties.EAST };
		int max = -1; for (BlockState s : Block.BLOCK_STATE_REGISTRY) max = Math.max(max, Block.BLOCK_STATE_REGISTRY.getId(s));
		byte[][] rows = new byte[max + 1][]; int missing = 0;
		for (Block b : BuiltInRegistries.BLOCK) for (BlockState st : b.getStateDefinition().getPossibleStates()) {
			String id = BuiltInRegistries.BLOCK.getKey(b).toString(), name = id.substring(10); Out o = new Out();
			BlockStateModel bm = result.blockStateModels().get(st); if (bm == null) { missing++; bm = result.missingModels().block(); }
			o.i32(st.getRenderShape() == RenderShape.MODEL ? model(bm, st) : -1);
			boolean coll; float shade; try { coll = st.isCollisionShapeFullBlock(EmptyBlockGetter.INSTANCE, BlockPos.ZERO); } catch (Throwable t) { coll = false; } try { shade = st.getShadeBrightness(EmptyBlockGetter.INSTANCE, BlockPos.ZERO); } catch (Throwable t) { shade = 1; }
			o.u8((coll ? 1 : 0) | (st.emissiveRendering() ? 2 : 0) | (st.isLightPermeable() ? 4 : 0) | (st.isSolidRender() ? 8 : 0) | (st.isAir() ? 16 : 0) | (st.isSolid() ? 32 : 0) | (b instanceof HalfTransparentBlock || b instanceof LeavesBlock ? 64 : 0) | (flow.contains(id) ? 128 : 0)).u8(st.getLightEmission()).f(shade);
			for (int d = 0; d < 6; d++) o.u16(shape(st.getFaceOcclusionShape(Direction.from3DDataValue(d))));
			BlockPos p = new BlockPos(5, 70, 9); int[] so = {0, 0, 0}; long seed = st.getSeed(p); boolean found = false;
			for (int dy = 0; dy >= -1 && !found; dy--) for (int dx = -1; dx <= 1 && !found; dx++) for (int dz = -1; dz <= 1 && !found; dz++) { int x = dx == 0 ? 0 : dx, z = dz; if (net.minecraft.util.Mth.getSeed(5 + x, 70 + dy, 9 + z) == seed) { so = new int[]{x, dy, z}; found = true; } }
			if (!found) System.out.println("no seed offset for " + st);
			o.u8(so[0]).u8(so[1]).u8(so[2]);
			boolean y = false; if (st.hasOffsetFunction()) for (int i = 0; i < 40; i++) y |= st.getOffset(new BlockPos(i, 0, 3 * i)).y != 0;
			o.u8(st.hasOffsetFunction() ? y ? 2 : 1 : 0).f((Float) maxH.invoke(b)).f((Float) maxV.invoke(b));
			int skip = b instanceof IceBlock ? 2 : b instanceof HalfTransparentBlock || b instanceof PowderSnowBlock ? 1 : b instanceof IronBarsBlock ? bars.contains(id) ? 4 : 3 : b instanceof MangroveRootsBlock ? 5 : 0, c = 0;
			for (int i = 0; i < 4; i++) if (st.hasProperty(conn[i]) && st.getValue(conn[i])) c |= 1 << i; if (ice.contains(id)) c |= 128;
			o.u8(skip).u8(c).u16(BuiltInRegistries.BLOCK.getId(b));
			for (int l = 0; l < 2; l++) for (int v : tint(name, st, l)) o.u8(v);
			var f = st.getFluidState(); o.u8(f.isEmpty() ? 0 : BuiltInRegistries.FLUID.getKey(f.getType()).getPath().contains("water") ? 1 : 2).u8(f.isEmpty() ? 0 : f.getAmount()).u8(!f.isEmpty() && f.isFalling() ? 1 : 0);
			for (int d = 0; d < 6; d++) { Direction face = Direction.from3DDataValue(d); VoxelShape occ = st.getFaceOcclusionShape(face);
				o.u8(occ == Shapes.empty() ? 0 : occ == Shapes.block() ? 16 : covers.computeIfAbsent(d + ":" + shape(occ), k -> { int h = 16; while (h > 0 && !Shapes.blockOccludes(Shapes.box(0, 0, 0, 1, h / 16.0, 1), occ, face.getOpposite())) h--; return h; })); }
			rows[Block.BLOCK_STATE_REGISTRY.getId(st)] = o.b.toByteArray();
		}
		Out o = new Out(); o.b.write("MCM1".getBytes(StandardCharsets.US_ASCII));
		o.i32(sprites.size()); for (String s : sprites.keySet()) { byte[] n = s.getBytes(StandardCharsets.UTF_8); o.u8(n.length); o.b.write(n); }
		o.i32(parts.size()); for (byte[] p : parts) o.b.write(p); o.i32(models.size()); for (byte[] p : models) o.b.write(p);
		int n = shapes.size(); byte[] bits = new byte[(n * n + 7) / 8];
		for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) if (Shapes.joinIsNotEmpty(shapes.get(i), shapes.get(j), BooleanOp.ONLY_FIRST)) bits[(i * n + j) >> 3] |= 1 << ((i * n + j) & 7);
		o.i32(n); o.b.write(bits); o.i32(rows.length); for (byte[] r : rows) o.b.write(r);
		Files.write(Path.of(a[0]), o.b.toByteArray());
		System.out.printf("states %d (missing %d), models %d, parts %d, sprites %d, occlusion shapes %d, %d bytes, row %d%n", rows.length, missing, models.size(), parts.size(), sprites.size(), n, o.b.size(), rows[0].length);
		System.exit(0);
	}
}
