import java.nio.file.*;
import java.util.*;
import net.minecraft.core.component.*;
import net.minecraft.core.registries.*;
import net.minecraft.server.Bootstrap;
import net.minecraft.world.item.*;

/** The default components of every item, one line each: name TAB component ids with commas TAB default song TAB default instrument. Read by Gui/MCItemValues.cpp. */
public class DumpItemDefaults {
	static String key(Object v) { if (v == null) return ""; var m = java.util.regex.Pattern.compile("(?:jukebox_song|instrument) / minecraft:(\\w+)").matcher(v.toString()); return m.find() ? m.group(1) : "?" + v; }
	public static void main(String[] a) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion(); Bootstrap.bootStrap();
		var lookup = net.minecraft.data.registries.VanillaRegistries.createReloadableLookup(net.minecraft.data.registries.VanillaRegistries.createWorldLookup());
		BuiltInRegistries.DATA_COMPONENT_INITIALIZERS.build(lookup).forEach(p -> p.apply());
		StringBuilder o = new StringBuilder();
		for (Item it : BuiltInRegistries.ITEM) {
			TreeSet<Integer> ids = new TreeSet<>(); for (var c : new ItemStack(it).getComponents()) ids.add(BuiltInRegistries.DATA_COMPONENT_TYPE.getId(c.type()));
			o.append(BuiltInRegistries.ITEM.getKey(it).getPath()).append('\t').append(String.join(",", ids.stream().map(String::valueOf).toList())).append('\t').append(key(it.components().get(DataComponents.JUKEBOX_PLAYABLE))).append('\t').append(key(it.components().get(DataComponents.INSTRUMENT))).append('\n');
		}
		Files.writeString(Path.of(a[0]), o); System.out.println("written " + o.length());
	}
}
