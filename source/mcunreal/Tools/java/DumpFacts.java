import java.nio.file.*;
import java.util.*;
import com.google.gson.*;
import net.minecraft.core.registries.*;
import net.minecraft.server.Bootstrap;

/** Lists the picture scripts need, asked from the running game: items in the order of their numbers, effects (true = helpful), particles (true = drawn at any setting). args: facts.json blockstatedump.tsv (number of the state, number of the block, name, state in words). Used by launcher/setup on the player's own computer. */
public class DumpFacts {
	public static void main(String[] a) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion(); Bootstrap.bootStrap(); JsonObject o = new JsonObject();
		JsonArray items = new JsonArray(); for (var i : BuiltInRegistries.ITEM) items.add(BuiltInRegistries.ITEM.getKey(i).getPath()); o.add("items", items);
		JsonArray effects = new JsonArray(); for (var e : BuiltInRegistries.MOB_EFFECT) { JsonArray p = new JsonArray(); p.add(BuiltInRegistries.MOB_EFFECT.getKey(e).getPath()); p.add(e.isBeneficial()); effects.add(p); } o.add("effects", effects);
		JsonArray parts = new JsonArray(); for (var t : BuiltInRegistries.PARTICLE_TYPE) { JsonArray p = new JsonArray(); p.add(BuiltInRegistries.PARTICLE_TYPE.getKey(t).getPath()); p.add(t.getOverrideLimiter()); parts.add(p); } o.add("particles", parts);
		Files.writeString(Path.of(a[0]), o.toString());
		StringBuilder b = new StringBuilder(); for (var st : net.minecraft.world.level.block.Block.BLOCK_STATE_REGISTRY) b.append(net.minecraft.world.level.block.Block.getId(st)).append('\t').append(BuiltInRegistries.BLOCK.getId(st.getBlock())).append('\t').append(BuiltInRegistries.BLOCK.getKey(st.getBlock())).append('\t').append(st).append('\n');
		Files.writeString(Path.of(a[1]), b.toString()); System.out.println(items.size() + " items, " + effects.size() + " effects, " + parts.size() + " particles"); System.exit(0);
	}
}
