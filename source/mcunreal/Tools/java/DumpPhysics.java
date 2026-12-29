import com.google.gson.*;
import java.io.*;
import java.lang.reflect.Field;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import net.minecraft.core.*;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.server.Bootstrap;
import net.minecraft.world.level.EmptyBlockGetter;
import net.minecraft.world.level.block.*;
import net.minecraft.world.level.block.state.BlockState;
import net.minecraft.world.level.material.*;
import net.minecraft.world.phys.Vec3;
import net.minecraft.world.phys.shapes.*;

/** Dumps, per 26.4 block state, everything player physics needs, computed by Minecraft's own code.
 *  Output (little endian), read by Player/MCPhysicsData.cpp:
 *  'MCP1' | i32 nShapes { u8 nx,ny,nz coords; f64 coords x,y,z; ceil(cells/8) bytes full bits, index (x*ny1+y)*nz1+z }
 *  | i32 nStates { u16 collision; u16 outline; f32 friction,speed,jump,bounce; u32 flags; u8 fluid,amount,falling,special,facing,offsetType; f32 maxHorizOffset } */
public class DumpPhysics {
	static final Map<String, Integer> shapeIds = new LinkedHashMap<>();
	static final List<byte[]> shapes = new ArrayList<>();
	static Field discrete;

	static int shapeId(VoxelShape s) throws Exception {
		DiscreteVoxelShape d = (DiscreteVoxelShape) discrete.get(s);
		var xs = s.getCoords(Direction.Axis.X); var ys = s.getCoords(Direction.Axis.Y); var zs = s.getCoords(Direction.Axis.Z);
		int nx = xs.size(), ny = ys.size(), nz = zs.size();
		if (s.isEmpty()) { nx = ny = nz = 0; }
		int cells = nx == 0 ? 0 : (nx - 1) * (ny - 1) * (nz - 1);
		ByteBuffer b = ByteBuffer.allocate(3 + 8 * (nx + ny + nz) + (cells + 7) / 8).order(ByteOrder.LITTLE_ENDIAN);
		if (nx > 255 || ny > 255 || nz > 255) throw new IllegalStateException("shape too fine");
		b.put((byte) nx).put((byte) ny).put((byte) nz);
		for (int i = 0; i < nx; i++) b.putDouble(xs.getDouble(i));
		for (int i = 0; i < ny; i++) b.putDouble(ys.getDouble(i));
		for (int i = 0; i < nz; i++) b.putDouble(zs.getDouble(i));
		byte[] bits = new byte[(cells + 7) / 8];
		for (int x = 0, i = 0; x < nx - 1; x++) for (int y = 0; y < ny - 1; y++) for (int z = 0; z < nz - 1; z++, i++)
			if (d.isFull(x, y, z)) bits[i >> 3] |= (byte) (1 << (i & 7));
		b.put(bits);
		String key = Base64.getEncoder().encodeToString(b.array());
		Integer id = shapeIds.get(key);
		if (id == null) { id = shapes.size(); shapeIds.put(key, id); shapes.add(b.array()); }
		return id;
	}

	static Set<String> tag(String name) throws Exception {
		Set<String> out = new HashSet<>();
		try (InputStream in = DumpPhysics.class.getResourceAsStream("/data/minecraft/tags/block/" + name + ".json")) {
			if (in == null) throw new FileNotFoundException("tag " + name);
			for (JsonElement e : JsonParser.parseString(new String(in.readAllBytes(), StandardCharsets.UTF_8)).getAsJsonObject().getAsJsonArray("values")) {
				String v = e.isJsonObject() ? e.getAsJsonObject().get("id").getAsString() : e.getAsString();
				if (v.startsWith("#")) out.addAll(tag(v.substring(v.indexOf(':') + 1))); else out.add(v);
			}
		}
		return out;
	}

	public static void main(String[] args) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion();
		Bootstrap.bootStrap();
		discrete = VoxelShape.class.getDeclaredField("shape"); discrete.setAccessible(true);
		var maxHoriz = net.minecraft.world.level.block.state.BlockBehaviour.class.getDeclaredMethod("getMaxHorizontalOffset"); maxHoriz.setAccessible(true);
		Set<String> climbable = tag("climbable"), fences = tag("fences"), walls = tag("walls"), blocksFlow = tag("blocks_fluid_flow"),
			glide = tag("can_glide_through"), noBounce = tag("suppresses_bounce");
		// BlockBehaviour.isSuffocating asks the tag causes_suffocation; no server has bound the tags here, so bind that one
		Set<String> suffocates = tag("causes_suffocation"); java.lang.reflect.Method bind = net.minecraft.core.Holder.Reference.class.getDeclaredMethod("bindTags", java.util.Collection.class); bind.setAccessible(true);
		for (Block b : BuiltInRegistries.BLOCK) bind.invoke(b.builtInRegistryHolder(), suffocates.contains(BuiltInRegistries.BLOCK.getKey(b).toString()) ? java.util.List.of(net.minecraft.tags.BlockTags.CAUSES_SUFFOCATION) : java.util.List.of());
		int max = -1; for (Block b : BuiltInRegistries.BLOCK) for (BlockState s : b.getStateDefinition().getPossibleStates()) max = Math.max(max, Block.BLOCK_STATE_REGISTRY.getId(s));
		byte[][] rows = new byte[max + 1][];
		int failures = 0; Map<String, Integer> specials = new TreeMap<>();
		for (Block block : BuiltInRegistries.BLOCK) {
			String id = BuiltInRegistries.BLOCK.getKey(block).toString();
			for (BlockState st : block.getStateDefinition().getPossibleStates()) {
				VoxelShape coll, outl; boolean suff = false; int sturdy = 0;
				Vec3 off = st.getOffset(BlockPos.ZERO);
				try { coll = st.getCollisionShape(EmptyBlockGetter.INSTANCE, BlockPos.ZERO, CollisionContext.empty()); }
				catch (Throwable t) { coll = Shapes.block(); failures++; System.out.println("collision fallback " + st); }
				try { outl = st.getShape(EmptyBlockGetter.INSTANCE, BlockPos.ZERO, CollisionContext.empty()); }
				catch (Throwable t) { outl = Shapes.block(); failures++; System.out.println("outline fallback " + st); }
				try { suff = st.isSuffocating(EmptyBlockGetter.INSTANCE, BlockPos.ZERO); } catch (Throwable t) { failures++; }
				for (Direction dir : Direction.values()) try { if (st.isFaceSturdy(EmptyBlockGetter.INSTANCE, BlockPos.ZERO, dir)) sturdy |= 1 << dir.ordinal(); } catch (Throwable t) { failures++; }
				// Position-dependent offset (bamboo, flowers, dripstone): store shapes without the offset of BlockPos.ZERO.
				boolean hasOff = st.hasOffsetFunction();
				boolean collOff = false, outlOff = false;
				if (hasOff && off.lengthSqr() > 0) {
					VoxelShape c2 = st.getCollisionShape(EmptyBlockGetter.INSTANCE, new BlockPos(1, 0, 0), CollisionContext.empty());
					VoxelShape o2 = st.getShape(EmptyBlockGetter.INSTANCE, new BlockPos(1, 0, 0), CollisionContext.empty());
					collOff = !coll.isEmpty() && !coll.bounds().equals(c2.bounds()); outlOff = !outl.isEmpty() && !outl.bounds().equals(o2.bounds());
					if (collOff) coll = coll.move(off.scale(-1)); if (outlOff) outl = outl.move(off.scale(-1));
				}
				boolean yOff = hasOff && off.y != 0;
				FluidState f = st.getFluidState();
				int fluid = f.isEmpty() ? 0 : BuiltInRegistries.FLUID.getKey(f.getType()).getPath().contains("water") ? 1 : 2;
				int falling = !f.isEmpty() && f.isFalling() ? 1 : 0;
				int special = switch (id) {
					case "minecraft:cobweb" -> 1; case "minecraft:sweet_berry_bush" -> 2; case "minecraft:powder_snow" -> 3; case "minecraft:honey_block" -> 4;
					case "minecraft:bubble_column" -> st.getValue(BubbleColumnBlock.DRAG_DOWN) ? 6 : 5; case "minecraft:slime_block" -> 7; case "minecraft:ladder" -> 8;
					case "minecraft:scaffolding" -> st.getValue(ScaffoldingBlock.DISTANCE) != 0 && st.getValue(ScaffoldingBlock.BOTTOM) ? 10 : 9;
					case "minecraft:water" -> 11; case "minecraft:moving_piston" -> 12; default -> 0; };
				int facing = 0;
				if (block instanceof LadderBlock) facing = st.getValue(LadderBlock.FACING).ordinal();
				if (block instanceof TrapDoorBlock) { facing = st.getValue(TrapDoorBlock.FACING).ordinal(); if (st.getValue(TrapDoorBlock.OPEN)) special = 13; }
				if (special != 0) specials.merge(id, 1, Integer::sum);
				int flags = 0;
				if (climbable.contains(id)) flags |= 1; if (fences.contains(id)) flags |= 2; if (walls.contains(id)) flags |= 4; if (block instanceof FenceGateBlock) flags |= 8;
				if (blocksFlow.contains(id)) flags |= 16; if (glide.contains(id)) flags |= 32; if (noBounce.contains(id)) flags |= 64; if (suff) flags |= 128;
				if (st.isAir()) flags |= 256; if (st.hasLargeCollisionShape()) flags |= 512; if (block instanceof IceBlock) flags |= 1024;
				if (collOff) flags |= 2048; if (outlOff) flags |= 4096;
				flags |= sturdy << 16;
				Float maxOff = (Float) maxHoriz.invoke(block);
				ByteBuffer r = ByteBuffer.allocate(4 + 16 + 4 + 6 + 4).order(ByteOrder.LITTLE_ENDIAN);
				r.putShort((short) shapeId(coll)).putShort((short) shapeId(outl)).putFloat(block.getFriction()).putFloat(block.getSpeedFactor()).putFloat(block.getJumpFactor()).putFloat(block.getBounceRestitution())
					.putInt(flags).put((byte) fluid).put((byte) (f.isEmpty() ? 0 : f.getAmount())).put((byte) falling).put((byte) special).put((byte) facing).put((byte) (hasOff ? (yOff ? 2 : 1) : 0)).putFloat(maxOff);
				rows[Block.BLOCK_STATE_REGISTRY.getId(st)] = r.array();
			}
		}
		try (OutputStream o = new BufferedOutputStream(Files.newOutputStream(Path.of(args[0])))) {
			o.write("MCP1".getBytes(StandardCharsets.US_ASCII));
			o.write(ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(shapes.size()).array()); for (byte[] s : shapes) o.write(s);
			o.write(ByteBuffer.allocate(4).order(ByteOrder.LITTLE_ENDIAN).putInt(rows.length).array()); for (byte[] r : rows) o.write(r);
		}
		System.out.println("states " + rows.length + " shapes " + shapes.size() + " fallbacks " + failures + " specials " + specials);
		System.out.println("water drag " + Fluids.WATER.getDrag() + " lava drag " + Fluids.LAVA.getDrag() + " climbable " + climbable.size() + " noBounce " + noBounce + " blocksFlow " + blocksFlow.size());
	}
}
