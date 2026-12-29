import com.google.gson.*;
import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import net.minecraft.core.BlockPos;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.server.Bootstrap;
import net.minecraft.util.RandomSource;
import net.minecraft.world.level.Level;
import net.minecraft.world.level.block.*;
import net.minecraft.world.level.block.state.BlockState;
import net.minecraft.world.level.block.state.properties.*;

/** Block sounds per state. Little endian, read by Sound/MCBlockSounds.cpp:
 *  'MBS1' | i32 nSets { f32 volume, f32 pitch, 5 x str (break, step, place, hit, fall; empty = none) } | i32 nStates { u16 set (65535 none), u8 flags, u8 fall kind, f32 fall distance reduction }
 *  flags: 1 inside step sound, 2 combination step sound, 4 crystal sound, 8 the block has its own animateTick
 *  fall kind: 0 Block.fallOn, 1 hay, 2 honey, 3 slime, 4 pointed tip up, 5 powder snow */
public class DumpBlockSounds {
	static ByteBuffer le(int n) { return ByteBuffer.allocate(n).order(ByteOrder.LITTLE_ENDIAN); }
	static void str(OutputStream o, String s) throws IOException { byte[] b = s.getBytes(StandardCharsets.UTF_8); o.write(le(2).putShort((short) b.length).array()); o.write(b); }
	static String sound(JsonObject j, String k) {
		if (!j.has(k)) return "";
		JsonElement e = j.get(k); // an inline event is { sound_id, range }; the range is only used by the server
		String s = e.isJsonPrimitive() ? e.getAsString() : e.getAsJsonObject().get("sound_id").getAsString(); return s.startsWith("minecraft:") ? s.substring(10) : s;
	}
	public static void main(String[] args) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion(); Bootstrap.bootStrap();
		Set<String> inside = DumpTags.tag("inside_step_sound_blocks"), combo = DumpTags.tag("combination_step_sound_blocks"), crystal = DumpTags.tag("crystal_sound_blocks");
		int max = -1; for (Block b : BuiltInRegistries.BLOCK) for (BlockState s : b.getStateDefinition().getPossibleStates()) max = Math.max(max, Block.BLOCK_STATE_REGISTRY.getId(s));
		ByteBuffer out = le(8 * (max + 1)); LinkedHashMap<String, Integer> sets = new LinkedHashMap<>(); int none = 0, animated = 0; int[] kinds = new int[6];
		for (Block block : BuiltInRegistries.BLOCK) {
			String id = BuiltInRegistries.BLOCK.getKey(block).toString();
			boolean anim = block.getClass().getMethod("animateTick", BlockState.class, Level.class, BlockPos.class, RandomSource.class).getDeclaringClass() != Block.class; if (anim) animated++;
			for (BlockState s : block.getStateDefinition().getPossibleStates()) {
				var key = s.getSounds(); int set = 65535;
				if (key.isPresent()) { String k = key.get().identifier().getPath(); Integer at = sets.get(k); if (at == null) sets.put(k, at = sets.size()); set = at; } else none++;
				int kind = block instanceof HayBlock ? 1 : block instanceof HoneyBlock ? 2 : block instanceof SlimeBlock ? 3 : block instanceof PowderSnowBlock ? 5 : 0;
				if (block instanceof SpeleothemBlock && s.getValue(BlockStateProperties.VERTICAL_DIRECTION) == net.minecraft.core.Direction.UP && s.toString().contains("thickness=tip,")) kind = 4;
				if (block instanceof SpeleothemBlock && s.toString().contains("vertical_direction=up") && s.toString().matches(".*thickness=tip[,\\]].*")) kind = 4;
				kinds[kind]++;
				int p = 8 * Block.BLOCK_STATE_REGISTRY.getId(s);
				out.putShort(p, (short) set); out.put(p + 2, (byte) ((inside.contains(id) ? 1 : 0) | (combo.contains(id) ? 2 : 0) | (crystal.contains(id) ? 4 : 0) | (anim ? 8 : 0))); out.put(p + 3, (byte) kind); out.putFloat(p + 4, block.getFallDistanceReduction());
			}
		}
		try (OutputStream o = new BufferedOutputStream(Files.newOutputStream(Path.of(args[0])))) {
			o.write("MBS1".getBytes(StandardCharsets.US_ASCII)); o.write(le(4).putInt(sets.size()).array());
			for (String k : sets.keySet()) try (InputStream in = DumpBlockSounds.class.getResourceAsStream("/data/minecraft/block_sound_set/" + k + ".json")) {
				JsonObject j = JsonParser.parseString(new String(in.readAllBytes(), StandardCharsets.UTF_8)).getAsJsonObject();
				o.write(le(8).putFloat(j.has("volume") ? j.get("volume").getAsFloat() : 1.0F).putFloat(j.has("pitch") ? j.get("pitch").getAsFloat() : 1.0F).array());
				for (String f : new String[] { "break_sound", "step_sound", "place_sound", "hit_sound", "fall_sound" }) str(o, sound(j, f));
			}
			o.write(le(4).putInt(max + 1).array()); o.write(out.array());
		}
		if (args.length > 1) Files.write(Path.of(args[1]), sets.keySet()); // the names of the sets in the same order: a data pack may bring other sounds for them
		System.out.println("states " + (max + 1) + ", sets " + sets.size() + ", silent states " + none + ", animated blocks " + animated + ", fall kinds " + Arrays.toString(kinds));
	}
}
