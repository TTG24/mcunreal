import com.google.gson.*;
import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import net.minecraft.core.*;
import net.minecraft.core.component.*;
import net.minecraft.core.registries.*;
import net.minecraft.server.Bootstrap;
import net.minecraft.world.entity.EntityType;
import net.minecraft.world.item.*;
import net.minecraft.world.item.component.*;
import net.minecraft.world.level.EmptyBlockGetter;
import net.minecraft.world.level.block.*;
import net.minecraft.world.level.block.state.*;

/** Mining, item use and entity size tables, computed by Minecraft's own code. Little endian, read by Player/MCGameplayData.cpp:
 *  'MCG1' | i32 nStates { f32 hardness; u16 blockId; u8 flags (1 needs correct tool, 2 has a use action) }
 *  | i32 nBlocks | i32 nItems { u8 flags (1 block item, 2 food, 4 always edible, 8 has tool, 16 hold to use); i32 useTicks; if tool: f32 default; nBlocks x { f32 speed; u8 correct } }
 *  | i32 nEntityTypes { f32 width, height, eye } */
public class DumpGameplay {
	static final Map<String, Set<String>> tags = new HashMap<>();
	static Set<String> tag(String name) {
		if (tags.containsKey(name)) return tags.get(name);
		Set<String> out = new HashSet<>();
		try (InputStream in = DumpGameplay.class.getResourceAsStream("/data/minecraft/tags/block/" + name + ".json")) {
			if (in == null) throw new FileNotFoundException("tag " + name);
			for (JsonElement e : JsonParser.parseString(new String(in.readAllBytes(), StandardCharsets.UTF_8)).getAsJsonObject().getAsJsonArray("values")) {
				String v = e.isJsonObject() ? e.getAsJsonObject().get("id").getAsString() : e.getAsString();
				if (v.startsWith("#")) out.addAll(tag(v.substring(v.indexOf(':') + 1))); else out.add(v);
			}
		} catch (IOException e) { throw new UncheckedIOException(e); }
		tags.put(name, out); return out;
	}
	static boolean overrides(Class<?> c, String method) {
		for (; c != null && c != BlockBehaviour.class; c = c.getSuperclass()) for (var m : c.getDeclaredMethods()) if (m.getName().equals(method)) return true;
		return false;
	}
	static ByteBuffer le(int n) { return ByteBuffer.allocate(n).order(ByteOrder.LITTLE_ENDIAN); }

	public static void main(String[] args) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion();
		Bootstrap.bootStrap();
		// Item defaults are bound from the registries after bootstrap.
		var lookup = net.minecraft.data.registries.VanillaRegistries.createReloadableLookup(net.minecraft.data.registries.VanillaRegistries.createWorldLookup());
		BuiltInRegistries.DATA_COMPONENT_INITIALIZERS.build(lookup).forEach(p -> p.apply());
		int max = -1; for (Block b : BuiltInRegistries.BLOCK) for (BlockState s : b.getStateDefinition().getPossibleStates()) max = Math.max(max, Block.BLOCK_STATE_REGISTRY.getId(s));
		byte[][] states = new byte[max + 1][]; int interactive = 0;
		for (Block block : BuiltInRegistries.BLOCK) {
			boolean use = overrides(block.getClass(), "useWithoutItem") || overrides(block.getClass(), "useItemOn"); if (use) interactive++;
			for (BlockState s : block.getStateDefinition().getPossibleStates())
				states[Block.BLOCK_STATE_REGISTRY.getId(s)] = le(7).putFloat(s.getDestroySpeed(EmptyBlockGetter.INSTANCE, BlockPos.ZERO)).putShort((short) BuiltInRegistries.BLOCK.getId(block))
					.put((byte) ((s.requiresCorrectToolForDrops() ? 1 : 0) | (use ? 2 : 0))).array();
		}
		int nBlocks = BuiltInRegistries.BLOCK.size(), tools = 0, foods = 0, hold = 0;
		ByteArrayOutputStream items = new ByteArrayOutputStream(); int nItems = 0;
		for (Item item : BuiltInRegistries.ITEM) {
			nItems++;
			DataComponentMap c = item.components();
			Tool tool = c.get(DataComponents.TOOL); Consumable eat = c.get(DataComponents.CONSUMABLE); var food = c.get(DataComponents.FOOD);
			String cls = item.getClass().getSimpleName();
			boolean holdUse = Set.of("BowItem", "CrossbowItem", "TridentItem", "SpyglassItem", "BrushItem", "InstrumentItem", "ShieldItem").contains(cls) || c.has(DataComponents.BLOCKS_ATTACKS);
			int ticks = eat != null ? eat.consumeTicks() : holdUse ? 72000 : 0;
			int flags = (item instanceof BlockItem ? 1 : 0) | (food != null ? 2 : 0) | (food != null && food.canAlwaysEat() || eat != null && food == null ? 4 : 0) | (tool != null ? 8 : 0) | (holdUse ? 16 : 0);
			items.write(le(5).put((byte) flags).putInt(ticks).array());
			if (food != null) foods++; if (holdUse) hold++;
			if (tool == null) continue;
			tools++;
			ByteBuffer b = le(4 + 5 * nBlocks).putFloat(tool.defaultMiningSpeed());
			for (Block block : BuiltInRegistries.BLOCK) {
				String id = BuiltInRegistries.BLOCK.getKey(block).toString();
				float speed = tool.defaultMiningSpeed(); boolean gotSpeed = false, correct = false, gotCorrect = false;
				for (Tool.Rule r : tool.rules()) {
					var key = r.blocks().unwrapKey();
					boolean in = key.isPresent() ? tag(key.get().location().getPath()).contains(id) : r.blocks().stream().anyMatch(h -> h.value() == block);
					if (!in) continue;
					if (!gotSpeed && r.speed().isPresent()) { speed = r.speed().get(); gotSpeed = true; }
					if (!gotCorrect && r.correctForDrops().isPresent()) { correct = r.correctForDrops().get(); gotCorrect = true; }
				}
				b.putFloat(speed).put((byte) (correct ? 1 : 0));
			}
			items.write(b.array());
		}
		try (OutputStream o = new BufferedOutputStream(Files.newOutputStream(Path.of(args[0])))) {
			o.write("MCG1".getBytes(StandardCharsets.US_ASCII));
			o.write(le(4).putInt(states.length).array()); for (byte[] s : states) o.write(s);
			o.write(le(8).putInt(nBlocks).putInt(nItems).array()); o.write(items.toByteArray());
			o.write(le(4).putInt(BuiltInRegistries.ENTITY_TYPE.size()).array());
			for (EntityType<?> t : BuiltInRegistries.ENTITY_TYPE) { var d = t.getDimensions(); o.write(le(12).putFloat(d.width()).putFloat(d.height()).putFloat(d.eyeHeight()).array()); }
		}
		System.out.println("states " + states.length + " blocks " + nBlocks + " interactive " + interactive + " items " + nItems + " tools " + tools + " foods " + foods + " hold " + hold + " entities " + BuiltInRegistries.ENTITY_TYPE.size());
	}
}
