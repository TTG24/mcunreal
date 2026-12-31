package mcunreal.shadow;

import com.mojang.blaze3d.platform.InputConstants;
import com.mojang.blaze3d.vertex.VertexConsumer;
import java.io.*;
import java.net.*;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.util.*;
import mcunreal.shadow.door.*;
import net.minecraft.client.*;
import net.minecraft.client.particle.*;
import net.minecraft.client.renderer.*;
import net.minecraft.client.resources.sounds.*;
import net.minecraft.client.renderer.state.level.*;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.world.phys.Vec3;

/** The small things of mods: what flies, what sounds, their keys, and their way into the internet. */
public final class Extras {
	private Extras() {}

	// ---- whose is it?
	/** While a block of a mod does what blocks do for the eye and the ear. */
	public static boolean byMod; /** While a sound comes that the server has sent: MCUnreal has heard that one itself. */ public static boolean fromServer;
	private static boolean minecrafts(String n) { return n.startsWith("net.minecraft.") || n.startsWith("com.mojang.") || n.startsWith("mcunreal.") || n.startsWith("java.") || n.startsWith("jdk.") || n.startsWith("sun."); } private static boolean loaders(String n) { return n.startsWith("net.fabricmc.") || n.startsWith("net.neoforged.") || n.startsWith("net.minecraftforge.") || n.startsWith("cpw.mods.") || n.startsWith("org.spongepowered.") || n.startsWith("com.llamalad7."); }
	private static final Set<String> PASS = Set.of("net.minecraft.world.level.Level", "net.minecraft.client.multiplayer.ClientLevel", "net.minecraft.client.particle.ParticleEngine", "net.minecraft.client.renderer.LevelRenderer", "net.minecraft.client.sounds.SoundManager", "net.minecraft.world.level.LevelAccessor", "net.minecraft.world.entity.Entity", "net.minecraft.client.renderer.LevelEventHandler");
	/** Has a mod asked for it, not Minecraft? The first one behind the go-betweens says it. */
	private static boolean asked() { return StackWalker.getInstance().walk(s -> s.skip(2).map(StackWalker.StackFrame::getClassName).filter(n -> !PASS.contains(n) && !n.startsWith("mcunreal.") && !n.startsWith("java.")).findFirst().map(n -> !minecrafts(n) && !loaders(n)).orElse(false)); }

	// ---- particles
	private static final Map<Particle, Integer> flying = new WeakHashMap<>(); private static int count; private static long flown; private static boolean told; private static final QuadParticleRenderState one = new QuadParticleRenderState();
	public static void made(net.minecraft.core.particles.ParticleOptions what, Particle p) { if (p == null) return; var id = BuiltInRegistries.PARTICLE_TYPE.getKey(what.getType()); if (byMod || id != null && !id.getNamespace().equals("minecraft") || asked()) flying.put(p, ++count); }
	public static void added(Particle p) { if (!flying.containsKey(p) && !p.getClass().getName().startsWith("net.minecraft.")) flying.put(p, ++count); }
	static void step(Minecraft c, CameraRenderState eye, float part) {
		long now = System.nanoTime(); if (now - flown < 30_000_000L) return; flown = now; if (flying.isEmpty() && !told) return; var camera = c.gameRenderer.mainCamera(); Vec3 at = camera.position(); var o = new ByteArrayOutputStream(); var d = new DataOutputStream(o); int[] n = { 0 };
		try {
			for (var i = new ArrayList<>(flying.entrySet()).iterator(); i.hasNext(); ) {
				var e = i.next(); Particle p = e.getKey(); if (p == null) continue; if (!p.isAlive()) { flying.remove(p); continue; } if (!(p instanceof SingleQuadParticle q) || p.getBoundingBox().getCenter().distanceToSqr(at) > 64 * 64) continue; one.clear(); try { q.extract(one, camera, part); } catch (RuntimeException x) { flying.remove(p); continue; }
				for (var layer : one.layers()) { Corners v = new Corners(); one.buildLayer(layer, v); v.end(); for (int k = 0; k + 3 < v.all.size(); k += 4) { float u = 0, w = 0; for (int j = 0; j < 4; ++j) { u += v.all.get(k + j)[3] / 4; w += v.all.get(k + j)[4] / 4; } float[] uv = new float[4]; int pic = Shapes.picture(layer.textureAtlasLocation(), u, w, uv); if (pic == 0) continue; d.writeInt(e.getValue()); d.writeInt(pic); d.writeByte(layer.translucent() ? 1 : 0); for (int j = 0; j < 4; ++j) { float[] f = v.all.get(k + j); d.writeFloat(f[0]); d.writeFloat(f[1]); d.writeFloat(f[2]); d.writeFloat((f[3] - uv[0]) / (uv[1] - uv[0])); d.writeFloat((f[4] - uv[2]) / (uv[3] - uv[2])); } float[] f = v.all.get(k); d.writeInt(Float.floatToRawIntBits(f[5])); d.writeByte((int) f[6]); d.writeByte((int) f[7]); ++n[0]; } }
			}
			if (n[0] == 0 && !told) return; told = n[0] > 0; Shadow.say('p', ByteBuffer.allocate(28 + o.size()).putDouble(at.x).putDouble(at.y).putDouble(at.z).putInt(n[0]).put(o.toByteArray()).array());
		} catch (IOException e) { }
	}
	static void forget() { flying.clear(); told = false; running.clear(); }
	private static final class Corners implements VertexConsumer {
		final List<float[]> all = new ArrayList<>(); private float[] p; void end() { if (p != null) all.add(p); p = null; }
		@Override public VertexConsumer addVertex(float x, float y, float z) { end(); p = new float[] { x, y, z, 0, 0, Float.intBitsToFloat(-1), 0, 240 }; return this; } @Override public VertexConsumer setColor(int r, int g, int b, int a) { return setColor(a << 24 | r << 16 | g << 8 | b); } @Override public VertexConsumer setColor(int c) { p[5] = Float.intBitsToFloat(c); return this; }
		@Override public VertexConsumer setUv(float u, float v) { p[3] = u; p[4] = v; return this; } @Override public VertexConsumer setUv1(int u, int v) { return this; } @Override public VertexConsumer setUv2(int b, int s) { p[6] = Math.min(b, 240); p[7] = Math.min(s, 240); return this; } @Override public VertexConsumer setUv3(float u, float v) { return this; } @Override public VertexConsumer setNormal(float x, float y, float z) { return this; } @Override public VertexConsumer setLineWidth(float w) { return this; }
	}

	// ---- sounds
	private static final Map<SoundInstance, Integer> running = new IdentityHashMap<>(); private static int sounds;
	public static void play(SoundInstance s, boolean ticks) {
		if (s == null || fromServer || running.containsKey(s)) return; boolean page = !Shadow.page().isEmpty() && s.getSource() == net.minecraft.sounds.SoundSource.UI; if (!(byMod || page || !s.getIdentifier().getNamespace().equals("minecraft") || !minecrafts(s.getClass().getName()) || asked())) return;
		try { if (!s.canPlaySound()) return; s.resolveAndSelectSound(Minecraft.getInstance().getSoundManager()); int id = ++sounds; if (s instanceof TickableSoundInstance || s.isLooping()) running.put(s, id); say('Z', id, s); } catch (RuntimeException e) { Shadow.LOGGER.debug("Sound", e); }
	}
	private static void say(char what, int id, SoundInstance s) { float loud = 1, high = 1; try { loud = s.getVolume(); high = s.getPitch(); } catch (RuntimeException e) { } byte[] name = s.getIdentifier().toString().getBytes(StandardCharsets.UTF_8); var file = s.getSound(); if (file != null) try { var r = net.minecraft.util.RandomSource.create(1); loud /= Math.max(1e-3f, file.getVolume().sample(r)); high /= Math.max(1e-3f, file.getPitch().sample(r)); } catch (RuntimeException e) { }
		Shadow.say(what, ByteBuffer.allocate(39 + name.length).putInt(id).put((byte) s.getSource().ordinal()).put((byte) ((s.isRelative() ? 1 : 0) | (s.isLooping() ? 2 : 0) | (s.getAttenuation() == SoundInstance.Attenuation.NONE ? 4 : 0) | (running.containsKey(s) ? 8 : 0))).putFloat(loud).putFloat(high).putDouble(s.getX()).putDouble(s.getY()).putDouble(s.getZ()).put((byte) 0).put(name).array()); }
	public static void stop(SoundInstance s) { Integer id = running.remove(s); if (id != null) Shadow.say('z', ByteBuffer.allocate(4).putInt(id).array()); }
	/** Twenty times a second: Minecraft would move those that go on, but nothing sounds here. */
	public static void tick() { if (running.isEmpty()) return; for (var e : new ArrayList<>(running.entrySet())) { SoundInstance s = e.getKey(); try { if (s instanceof TickableSoundInstance t) { t.tick(); if (t.isStopped()) { stop(s); continue; } } say('y', e.getValue(), s); } catch (RuntimeException x) { stop(s); } } }

	// ---- keys
	static void keys(Minecraft c) {
		StringBuilder o = new StringBuilder(); var own = Shadow.own(c.options); for (KeyMapping k : c.options.keyMappings) if (!own.contains(k.getName())) try { String is = k.saveString().split(":")[0]; var key = InputConstants.getKey(is); // NeoForge and Forge write Ctrl and the like behind the name
			o.append(k.getName()).append('\t').append(k.getCategory().label().getString()).append('\t').append(net.minecraft.client.resources.language.I18n.get(k.getName())).append('\t').append(key.getType() == InputConstants.Type.MOUSE ? "mouse" : "key").append('\t').append(key.getValue()).append('\t').append(is).append('\t').append(k.getDefaultKey().getName()).append('\n'); } catch (RuntimeException e) { Shadow.LOGGER.warn("The key {} is not understood: {}", k.getName(), e.toString()); } Shadow.say('H', o.toString());
	}
	static void key(Minecraft c, String name, String to) { for (KeyMapping k : c.options.keyMappings) if (k.getName().equals(name)) k.setKey(InputConstants.getKey(to)); KeyMapping.resetMapping(); c.options.save(); keys(c); }

	// ---- the internet
	/** Mods may ask their own servers, as in Minecraft. Minecraft itself stays silent: it has no account here, so there is nothing for it to say to Mojang or Microsoft. */
	static void net() {
		if (Boolean.getBoolean("mcunreal.shadow.offline")) return; for (String k : new String[] { "http.proxyHost", "https.proxyHost" }) if ("127.0.0.1".equals(System.getProperty(k))) System.clearProperty(k); final List<Proxy> nowhere = List.of(new Proxy(Proxy.Type.HTTP, new InetSocketAddress(Shadow.HERE, 9))), straight = List.of(Proxy.NO_PROXY); final String[] silent = { "minecraftservices.com", "mojang.com", "minecraft.net", "minecraft-services.net", "xboxlive.com", "live.com", "microsoft.com", "realms.minecraft.net" };
		ProxySelector.setDefault(new ProxySelector() { @Override public List<Proxy> select(URI u) { String h = u == null || u.getHost() == null ? "" : u.getHost().toLowerCase(Locale.ROOT); for (String s : silent) if (h.equals(s) || h.endsWith("." + s)) return nowhere; return straight; } @Override public void connectFailed(URI u, SocketAddress a, IOException e) { } });
	}
}
