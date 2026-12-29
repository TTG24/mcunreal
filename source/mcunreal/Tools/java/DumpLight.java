import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import net.minecraft.core.Direction;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.server.Bootstrap;
import net.minecraft.world.level.block.*;
import net.minecraft.world.level.block.state.BlockState;
import net.minecraft.world.level.lighting.LightEngine;
import net.minecraft.world.phys.AABB;
import net.minecraft.world.phys.shapes.VoxelShape;

/** What the light engine asks a block state. Little endian, read by World/MCLightEngine.cpp:
 *  'MCL1' | i32 nStates { u8 emission << 4 | dampening; u16 shape (0 = isEmptyShape) }
 *  | i32 nShapes { 6 faces in Direction order { 16 rows of u16 } }: row, bit = (z, x) for down/up, (y, x) for north/south, (y, z) for west/east */
public class DumpLight {
	static ByteBuffer le(int n) { return ByteBuffer.allocate(n).order(ByteOrder.LITTLE_ENDIAN); }
	static int offGrid = 0;
	static int cell(double v) { double g = v * 16.0; if (Math.abs(g - Math.rint(g)) > 1.0E-6) offGrid++; return (int) Math.rint(g); }
	static void face(VoxelShape s, Direction d, ByteBuffer out) {
		int[] rows = new int[16];
		for (AABB b : s.toAabbs()) {
			int u0, u1, v0, v1;
			switch (d.getAxis()) {
				case Y -> { u0 = cell(b.minX); u1 = cell(b.maxX); v0 = cell(b.minZ); v1 = cell(b.maxZ); }
				case Z -> { u0 = cell(b.minX); u1 = cell(b.maxX); v0 = cell(b.minY); v1 = cell(b.maxY); }
				default -> { u0 = cell(b.minZ); u1 = cell(b.maxZ); v0 = cell(b.minY); v1 = cell(b.maxY); }
			}
			for (int v = v0; v < v1; v++) for (int u = u0; u < u1; u++) rows[v] |= 1 << u;
		}
		for (int r : rows) out.putShort((short) r);
	}
	public static void main(String[] args) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion(); Bootstrap.bootStrap();
		int max = -1; for (Block b : BuiltInRegistries.BLOCK) for (BlockState s : b.getStateDefinition().getPossibleStates()) max = Math.max(max, Block.BLOCK_STATE_REGISTRY.getId(s));
		ByteBuffer states = le(3 * (max + 1)); Map<ByteBuffer, Integer> shapes = new LinkedHashMap<>(); shapes.put(ByteBuffer.wrap(new byte[192]), 0); int shaped = 0, lit = 0;
		for (Block block : BuiltInRegistries.BLOCK) for (BlockState s : block.getStateDefinition().getPossibleStates()) {
			int shape = 0;
			if (s.canOcclude() && s.useShapeForLightOcclusion()) {
				ByteBuffer f = le(192); for (Direction d : Direction.values()) face(LightEngine.getOcclusionShape(s, d), d, f);
				ByteBuffer key = ByteBuffer.wrap(f.array()); shaped++; if (!shapes.containsKey(key)) shapes.put(key, shapes.size());
				shape = shapes.get(key);
				if (shape == 0) { byte[] none = new byte[193]; none[192] = 1; ByteBuffer k = ByteBuffer.wrap(none); if (!shapes.containsKey(k)) shapes.put(k, shapes.size()); shape = shapes.get(k); } // useShape but nothing occluded: not "empty"
			}
			if (s.getLightEmission() > 0) lit++;
			int at = 3 * Block.BLOCK_STATE_REGISTRY.getId(s); states.put(at, (byte) (s.getLightEmission() << 4 | Math.min(15, s.getLightDampening()))); states.putShort(at + 1, (short) shape);
		}
		try (OutputStream o = new BufferedOutputStream(Files.newOutputStream(Path.of(args[0])))) {
			o.write("MCL1".getBytes(StandardCharsets.US_ASCII)); o.write(le(4).putInt(max + 1).array()); o.write(states.array());
			o.write(le(4).putInt(shapes.size()).array()); for (ByteBuffer k : shapes.keySet()) o.write(k.array(), 0, 192);
		}
		System.out.println("states " + (max + 1) + ", shaped " + shaped + ", shapes " + shapes.size() + ", emitting " + lit + ", off the 16 grid " + offGrid);
	}
}
