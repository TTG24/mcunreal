import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import net.minecraft.core.BlockPos;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.server.Bootstrap;
import net.minecraft.world.level.EmptyBlockGetter;
import net.minecraft.world.level.block.*;
import net.minecraft.world.level.block.state.BlockState;

/** Per-state facts for pistons, beacons and conduits, and the sound event ids. Little endian, read by World/MCBlockFx.cpp:
 *  'MCF1' | i32 nStates { u8 flags: 0-7 PushReaction ordinal, 8 block entity, 16 unbreakable, 32 stops beacon beams, 64 beacon base, 128 conduit frame; i32 beam colour (0 none) }
 *  | i32 nSounds { u16 length, utf8 } in registry order */
public class DumpBlockFacts {
	static ByteBuffer le(int n) { return ByteBuffer.allocate(n).order(ByteOrder.LITTLE_ENDIAN); }
	public static void main(String[] args) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion(); Bootstrap.bootStrap();
		Set<String> base = DumpTags.tag("beacon_base_blocks"), conduit = DumpTags.tag("conduit_effect_block");
		int max = -1; for (Block b : BuiltInRegistries.BLOCK) for (BlockState s : b.getStateDefinition().getPossibleStates()) max = Math.max(max, Block.BLOCK_STATE_REGISTRY.getId(s));
		ByteBuffer out = le(5 * (max + 1)); int[] reactions = new int[5]; int beams = 0;
		for (Block block : BuiltInRegistries.BLOCK) {
			String id = BuiltInRegistries.BLOCK.getKey(block).toString(); int beam = block instanceof BeaconBeamBlock b ? b.getColor() | 0xFF000000 : 0; if (beam != 0) beams++;
			for (BlockState s : block.getStateDefinition().getPossibleStates()) {
				int r = s.getPistonPushReaction().ordinal(); reactions[r]++;
				int f = r | (s.hasBlockEntity() ? 8 : 0) | (s.getDestroySpeed(EmptyBlockGetter.INSTANCE, BlockPos.ZERO) == -1.0F ? 16 : 0) | (s.getLightDampening() >= 15 && !s.is(Blocks.BEDROCK) ? 32 : 0) | (base.contains(id) ? 64 : 0) | (conduit.contains(id) ? 128 : 0);
				int at = 5 * Block.BLOCK_STATE_REGISTRY.getId(s); out.put(at, (byte) f); out.putInt(at + 1, beam);
			}
		}
		int sounds = 0;
		try (OutputStream o = new BufferedOutputStream(Files.newOutputStream(Path.of(args[0])))) {
			o.write("MCF1".getBytes(StandardCharsets.US_ASCII)); o.write(le(4).putInt(max + 1).array()); o.write(out.array());
			o.write(le(4).putInt(BuiltInRegistries.SOUND_EVENT.size()).array());
			for (var s : BuiltInRegistries.SOUND_EVENT) { byte[] b = BuiltInRegistries.SOUND_EVENT.getKey(s).getPath().getBytes(StandardCharsets.UTF_8); o.write(le(2).putShort((short) b.length).array()); o.write(b); sounds++; }
		}
		System.out.println("states " + (max + 1) + ", reactions " + Arrays.toString(reactions) + ", beam blocks " + beams + ", sounds " + sounds + ", base " + base.size() + ", conduit " + conduit.size());
	}
}
