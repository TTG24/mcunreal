import com.google.gson.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.util.*;

/** Block tags straight from the jar's data pack. */
class DumpTags {
	static Set<String> tag(String name) throws Exception {
		Set<String> out = new HashSet<>();
		try (InputStream in = DumpTags.class.getResourceAsStream("/data/minecraft/tags/block/" + name + ".json")) {
			if (in == null) throw new FileNotFoundException("tag " + name);
			for (JsonElement e : JsonParser.parseString(new String(in.readAllBytes(), StandardCharsets.UTF_8)).getAsJsonObject().getAsJsonArray("values")) {
				String v = e.isJsonObject() ? e.getAsJsonObject().get("id").getAsString() : e.getAsString();
				if (v.startsWith("#")) out.addAll(tag(v.substring(v.indexOf(':') + 1))); else out.add(v);
			}
		}
		return out;
	}
}
