import java.io.*;
import java.lang.reflect.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import java.util.jar.*;
import java.util.regex.*;
import java.util.stream.*;
import net.minecraft.client.animation.*;
import net.minecraft.client.model.*;
import net.minecraft.client.model.geom.*;
import net.minecraft.client.model.geom.builders.LayerDefinition;
import net.minecraft.server.Bootstrap;
import net.minecraft.world.entity.AnimationState;

/** Exports the 26.4 client's entity models. args: out.bin poses.txt fields.inl c264-source-dir client.jar
 *  out.bin (little endian): 'MCE1' | i32 nLayers { str name "pig#main", part } | i32 nAnims { str "Class.FIELD", f length, u8 loop, i32 nBones { str bone, i32 nChannels { u8 target (0 pos 1 rot 2 scale), i32 nKeys { f time, 3f pre, 3f post, u8 catmullrom } } } }
 *  part = { str name, 9f pose (x y z xRot yRot zRot xScale yScale zScale), u16 nCubes { u8 nFaces { 3f normal, 4 x (x y z u v) } }, u16 nChildren { part } }; str = u8 length + bytes
 *  poses.txt: the answer key. "CASE modelClass layer" , "S field value ...", then per part "path x y z xRot yRot zRot sx sy sz visible skipDraw". */
public class DumpEntities {
	static ByteArrayOutputStream b = new ByteArrayOutputStream();
	static void u8(int v) { b.write(v); } static void u16(int v) { u8(v); u8(v >> 8); } static void i32(int v) { u16(v); u16(v >> 16); } static void f(float v) { i32(Float.floatToIntBits(v)); }
	static void str(String s) { byte[] x = s.getBytes(StandardCharsets.UTF_8); u8(x.length); b.writeBytes(x); }
	static Object get(Object o, Class<?> c, String n) throws Exception { Field x = c.getDeclaredField(n); x.setAccessible(true); return x.get(o); }
	static void part(String name, ModelPart p) throws Exception {
		str(name); PartPose q = p.getInitialPose(); for (float v : new float[]{q.x(), q.y(), q.z(), q.xRot(), q.yRot(), q.zRot(), q.xScale(), q.yScale(), q.zScale()}) f(v);
		List<ModelPart.Cube> cubes = (List<ModelPart.Cube>) get(p, ModelPart.class, "cubes"); u16(cubes.size());
		for (ModelPart.Cube c : cubes) { u8(c.polygons.length); for (Object poly : c.polygons) { Object n = get(poly, poly.getClass(), "normal"); var v = (org.joml.Vector3fc) n; f(v.x()); f(v.y()); f(v.z());
			for (Object vt : (Object[]) get(poly, poly.getClass(), "vertices")) for (String k : new String[]{"x", "y", "z", "u", "v"}) f((Float) get(vt, vt.getClass(), k)); } }
		Map<String, ModelPart> ch = (Map<String, ModelPart>) get(p, ModelPart.class, "children"); u16(ch.size()); for (var e : ch.entrySet()) part(e.getKey(), e.getValue());
	}
	static void walk(String path, ModelPart p, PrintWriter w) throws Exception {
		w.printf(Locale.ROOT, "%s %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g %.6g %d %d%n", path, p.x, p.y, p.z, p.xRot, p.yRot, p.zRot, p.xScale, p.yScale, p.zScale, p.visible ? 1 : 0, p.skipDraw ? 1 : 0);
		for (var e : ((Map<String, ModelPart>) get(p, ModelPart.class, "children")).entrySet()) walk(path + "/" + e.getKey(), e.getValue(), w);
	}
	static List<Field> fields(Class<?> c) { List<Field> l = new ArrayList<>(); for (; c != null && c != Object.class; c = c.getSuperclass()) for (Field x : c.getDeclaredFields()) if (!Modifier.isStatic(x.getModifiers())) l.add(x); return l; }
	/** Deterministic test value; case 0 = defaults, others move everything numeric. */
	static float val(String n, int c) {
		float h = ((n.hashCode() * 31 + c * 7919) & 0xffff) / 65535f;
		return switch (n) { case "walkAnimationPos" -> 3.7f * c + 0.31f; case "walkAnimationSpeed" -> 0.35f * c; case "ageInTicks" -> 41.3f * c + 7; case "xRot" -> 25f * c - 40; case "yRot" -> 35f * c - 60; case "scale", "ageScale" -> 1; case "speedValue" -> 1 + c * 0.25f; default -> h; };
	}
	public static void main(String[] a) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion(); Bootstrap.bootStrap();
		Map<ModelLayerLocation, LayerDefinition> roots = LayerDefinitions.createRoots(); b.writeBytes("MCE1".getBytes());
		i32(roots.size()); for (var e : roots.entrySet()) { str(e.getKey().model().getPath() + "#" + e.getKey().layer()); part("root", e.getValue().bakeRoot()); }
		ByteArrayOutputStream head = b; b = new ByteArrayOutputStream(); int anims = 0; List<String> classes = new ArrayList<>();
		try (JarFile j = new JarFile(a[a.length - 1])) { j.stream().map(JarEntry::getName).filter(n -> n.endsWith(".class")).forEach(classes::add); }
		for (String cn : classes) if (cn.startsWith("net/minecraft/client/animation/definitions/")) { Class<?> c = Class.forName(cn.substring(0, cn.length() - 6).replace('/', '.'));
			for (Field x : c.getDeclaredFields()) if (x.getType() == AnimationDefinition.class) { x.setAccessible(true); AnimationDefinition d = (AnimationDefinition) x.get(null); anims++;
				str(c.getSimpleName() + "." + x.getName()); f(d.lengthInSeconds()); u8(d.looping() ? 1 : 0); i32(d.boneAnimations().size());
				for (var e : d.boneAnimations().entrySet()) { str(e.getKey()); i32(e.getValue().size()); for (AnimationChannel ch : e.getValue()) {
					u8(ch.target() == AnimationChannel.Targets.POSITION ? 0 : ch.target() == AnimationChannel.Targets.ROTATION ? 1 : 2); i32(ch.keyframes().length);
					for (Keyframe k : ch.keyframes()) { f(k.timestamp()); f(k.preTarget().x()); f(k.preTarget().y()); f(k.preTarget().z()); f(k.postTarget().x()); f(k.postTarget().y()); f(k.postTarget().z()); u8(k.interpolation() == AnimationChannel.Interpolations.CATMULLROM ? 1 : 0); } } } } }
		byte[] body = b.toByteArray(); b = head; i32(anims); b.writeBytes(body); Files.write(Path.of(a[0]), b.toByteArray()); if (a.length == 2) System.exit(0); // only the models, for the setup on a player's computer
		System.out.println("layers " + roots.size() + ", animations " + anims + ", bytes " + b.size());

		// which model class is baked from which layer: read from the renderers' source
		Map<String, Class<?>> modelByName = new HashMap<>(); for (String cn : classes) if (cn.startsWith("net/minecraft/client/model/") && cn.endsWith("Model.class")) { String n = cn.substring(0, cn.length() - 6).replace('/', '.'); modelByName.put(n.substring(n.lastIndexOf('.') + 1), Class.forName(n, false, DumpEntities.class.getClassLoader())); }
		Set<String> pairs = new TreeSet<>(); Pattern p = Pattern.compile("new (\\w+Model)(?:<[^>]*>)?\\(\\s*\\w+\\.bakeLayer\\(\\s*(?:ModelLayers\\.)?(\\w+)\\s*\\)");
		try (Stream<Path> s = Files.walk(Path.of(a[3], "net/minecraft/client/renderer"))) { for (Path q : s.filter(q -> q.toString().endsWith(".java")).toList()) { Matcher m = p.matcher(Files.readString(q)); while (m.find()) pairs.add(m.group(1) + " " + m.group(2)); } }
		// layers the renderers pass through variables
		for (String x : "GuardianModel GUARDIAN,GuardianModel ELDER_GUARDIAN,HoglinModel HOGLIN,HoglinModel ZOGLIN,LlamaModel LLAMA,LlamaModel TRADER_LLAMA,MinecartModel MINECART,SkeletonModel SKELETON,SkeletonModel STRAY,SkeletonModel WITHER_SKELETON,ZombieModel ZOMBIE,ZombieModel HUSK,SpiderModel SPIDER,SpiderModel CAVE_SPIDER,BoatModel OAK_BOAT,RaftModel BAMBOO_RAFT".split(",")) pairs.add(x);
		pairs.removeIf(x -> { try { ModelLayers.class.getDeclaredField(x.split(" ")[1]); return false; } catch (NoSuchFieldException e) { return true; } });
		TreeMap<String, String> types = new TreeMap<>(); int ok = 0, bad = 0;
		try (PrintWriter w = new PrintWriter(a[1], StandardCharsets.UTF_8)) {
			for (String pr : pairs) { String[] q = pr.split(" ");
				try {
					Class<?> c = modelByName.get(q[0]); ModelLayerLocation loc = (ModelLayerLocation) get(null, ModelLayers.class, q[1]);
					Constructor<?> ctor = null; for (Constructor<?> x : c.getDeclaredConstructors()) if (x.getParameterCount() == 1 && x.getParameterTypes()[0] == ModelPart.class) ctor = x; if (ctor == null) { System.out.println("no simple constructor: " + pr); bad++; continue; }
					ctor.setAccessible(true); Class<?> st = null; for (Class<?> k = c; k != null && st == null; k = k.getSuperclass()) for (Method m : k.getDeclaredMethods()) if (m.getName().equals("setupAnim") && !m.isBridge() && m.getParameterCount() == 1) { st = m.getParameterTypes()[0]; break; }
					// a generic parameter erases to its bound; prefer the renderer state class named after the model
					Class<?> forced = null; int retries = 0;
					for (int cs = 0; cs < 4; cs++) {
						ModelPart root = roots.get(loc).bakeRoot(); Object model = ctor.newInstance(root); Class<?> sc = forced != null ? forced : Modifier.isAbstract(st.getModifiers()) ? net.minecraft.client.renderer.entity.state.LivingEntityRenderState.class : st;
						Object state = sc.getDeclaredConstructor().newInstance(); StringBuilder line = new StringBuilder("S");
						for (Field x : fields(sc)) { x.setAccessible(true); Class<?> t = x.getType(); String n = x.getName();
							String kind = t == double.class ? "double" : t == float.class ? "float" : t == int.class ? "int32" : t == boolean.class ? "bool" : t == AnimationState.class ? "FMCAnimClock" : t.isEnum() ? "int32" : null; if (kind == null) continue;
							String old = types.putIfAbsent(n, kind); if (old != null && !old.equals(kind)) types.put(n, old.equals("float") || kind.equals("float") ? "float" : old);
							if (cs > 0 && !Modifier.isFinal(x.getModifiers())) { if (t == float.class) x.setFloat(state, val(n, cs)); else if (t == double.class) x.setDouble(state, val(n, cs) * 40); else if (t == boolean.class && !n.equals("isInvisible")) x.setBoolean(state, ((n.hashCode() >> cs) & 3) == 0); else if (t == int.class) x.setInt(state, (int) (val(n, cs) * 12)); }
							Object v = x.get(state);
							if (t == AnimationState.class) { AnimationState as = (AnimationState) v; if (cs > 0 && ((n.hashCode() >> cs) & 1) == 0) as.start((int) (val("ageInTicks", cs)) - 11); line.append(' ').append(n).append(' ').append(as.isStarted() ? (int) val("ageInTicks", cs) - 11 : -1); }
							else line.append(' ').append(n).append(' ').append(t == boolean.class ? ((Boolean) v ? 1 : 0) : t.isEnum() ? (v == null ? 0 : ((Enum<?>) v).ordinal()) : v);
						}
						StringWriter sw = new StringWriter(); PrintWriter t = new PrintWriter(sw);
						try { ((Model) model).setupAnim(state); walk("root", root, t); } catch (ClassCastException e) { Matcher m = Pattern.compile("cannot be cast to class (\\S+)").matcher(e.getMessage()); if (retries++ < 3 && m.find()) { forced = Class.forName(m.group(1)); cs--; continue; } System.out.println("cast " + pr + e); bad++; continue; }
						catch (Throwable e) { System.out.println("setupAnim " + pr + " case " + cs + ": " + e); bad++; continue; }
						t.flush(); w.printf("CASE %s %s %s %d%n%s%n%s", q[0], loc.model().getPath() + "#" + loc.layer(), sc.getSimpleName(), cs, line, sw); ok++;
					}
				} catch (Throwable e) { System.out.println("skip " + pr + ": " + e); bad++; }
			}
		}
		// every state class' plain fields, so translated pose code can use vanilla's names
		for (String cn : classes) if (cn.startsWith("net/minecraft/client/renderer/entity/state/") && cn.endsWith("RenderState.class") && !cn.contains("$")) for (Field x : Class.forName(cn.substring(0, cn.length() - 6).replace('/', '.')).getDeclaredFields()) if (!Modifier.isStatic(x.getModifiers())) { Class<?> t = x.getType();
			String kind = t == double.class ? "double" : t == float.class ? "float" : t == int.class || t.isEnum() ? "int32" : t == boolean.class ? "bool" : t == AnimationState.class ? "FMCAnimClock" : null; if (kind != null) types.putIfAbsent(x.getName(), kind); }
		try (PrintWriter w = new PrintWriter(Path.of(a[1]).resolveSibling("entity_enums.txt").toFile(), StandardCharsets.UTF_8)) { Set<Class<?>> seen = new LinkedHashSet<>();
			for (String cn : classes) if (cn.startsWith("net/minecraft/client/renderer/entity/state/") && !cn.contains("$")) { Class<?> c = Class.forName(cn.substring(0, cn.length() - 6).replace('/', '.')); for (Field x : c.getDeclaredFields()) if (x.getType().isEnum()) { w.println("FIELD " + x.getName() + " " + x.getType().getCanonicalName().replaceAll("^([a-z0-9_]+\\.)+", "")); seen.add(x.getType()); } }
			for (Class<?> e : seen) w.println("ENUM " + e.getCanonicalName().replaceAll("^([a-z0-9_]+\\.)+", "") + " " + Arrays.stream(e.getEnumConstants()).map(o -> ((Enum<?>) o).name()).collect(Collectors.joining(" "))); }
		try (PrintWriter w = new PrintWriter(a[2], StandardCharsets.UTF_8)) { w.print("// Every plain field of the 26.4 entity render states (generated by Tools/java/DumpEntities.java): MCF(type, name, default). Enums are ordinals.\n"); for (var e : types.entrySet()) w.printf("MCF(%s, %s, %s)%n", e.getValue(), e.getKey(), switch (e.getValue()) { case "float" -> e.getKey().matches("scale|ageScale|speedValue") ? "1.0f" : "0.0f"; case "int32" -> "0"; case "double" -> "0.0"; case "bool" -> "false"; default -> "{}"; }); }
		System.out.println("pairs " + pairs.size() + ", cases " + ok + ", failed " + bad + ", state fields " + types.size()); System.exit(0);
	}
}
