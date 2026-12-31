package mcunreal.tables;

import java.io.IOException;
import java.nio.file.*;
import java.util.*;
import net.minecraft.core.*;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.network.RegistryFriendlyByteBuf;
import net.minecraft.network.chat.Component;
import net.minecraft.network.chat.contents.TranslatableContents;
import net.minecraft.network.syncher.SynchedEntityData;
import net.minecraft.resources.Identifier;
import net.minecraft.server.MinecraftServer;
import net.minecraft.server.level.ServerLevel;
import net.minecraft.util.ClassTreeIdRegistry;
import net.minecraft.world.entity.*;
import net.minecraft.world.entity.animal.Animal;
import net.minecraft.world.entity.projectile.Projectile;
import net.minecraft.world.entity.projectile.arrow.AbstractArrow;
import net.minecraft.world.item.*;

/** What only a running world with the mods in it can tell: which of the game's creatures one of a mod comes from, what lies in the creative tabs, and what everything is called. */
public final class Learned {
	public static void write(MinecraftServer server, Path dir) {
		for (Part p : new Part[] { Learned::names, Learned::creatures, Learned::tabs, Learned::versions, Learned::shapes }) try { p.write(server, dir); } catch (Throwable t) { System.out.println("MCOWN LEARNFAILED\t" + t); t.printStackTrace(System.out); }
	}
	private interface Part { void write(MinecraftServer server, Path dir) throws Exception; }
	private static boolean ours(Identifier id) { return id == null || id.getNamespace().equals("minecraft"); }

	private static void names(MinecraftServer server, Path dir) throws IOException { // list, number, name
		StringBuilder o = new StringBuilder(); for (Registry<?> r : BuiltInRegistries.REGISTRY) names(r, o); Files.writeString(dir.resolve("mcmodnames.txt"), o);
	}
	private static <T> void names(Registry<T> r, StringBuilder o) { for (T t : r) { Identifier id = r.getKey(t); if (!ours(id)) o.append(r.key().identifier()).append('\t').append(r.getId(t)).append('\t').append(id).append('\n'); } }

	/** Number, name, the relative, how many of its synced values mean the same, how large it is beside the relative, wide and high. */
	private static void creatures(MinecraftServer server, Path dir) throws Exception {
		var f = SynchedEntityData.class.getDeclaredField("ID_REGISTRY"); f.setAccessible(true); ClassTreeIdRegistry values = (ClassTreeIdRegistry) f.get(null); Map<Class<?>, EntityType<?>> known = new HashMap<>(); ServerLevel level = server.overworld(); StringBuilder o = new StringBuilder();
		for (EntityType<?> t : BuiltInRegistries.ENTITY_TYPE) if (ours(BuiltInRegistries.ENTITY_TYPE.getKey(t))) { Entity e = make(t, level); if (e != null) known.putIfAbsent(e.getClass(), t); }
		for (EntityType<?> t : BuiltInRegistries.ENTITY_TYPE) {
			Identifier id = BuiltInRegistries.ENTITY_TYPE.getKey(t); if (ours(id)) continue; Entity e = make(t, level); if (e == null) continue; Class<?> c = e.getClass(); while (c != null && !known.containsKey(c)) c = c.getSuperclass();
			EntityType<?> like = c == null ? null : known.get(c); if (like == null) { c = e.getClass(); while (!c.getName().startsWith("net.minecraft.")) c = c.getSuperclass(); like = stand(e, t); } int same = values.getLastIdFor(c) + 1;
			o.append(BuiltInRegistries.ENTITY_TYPE.getId(t)).append('\t').append(id).append('\t').append(like == null ? "" : BuiltInRegistries.ENTITY_TYPE.getKey(like)).append('\t').append(same).append('\t').append(like == null ? 1 : t.getHeight() / like.getHeight()).append('\t').append(t.getWidth()).append('\t').append(t.getHeight()).append('\n');
		}
		Files.writeString(dir.resolve("mcmodcreatures.txt"), o);
	}
	private static Entity make(EntityType<?> t, ServerLevel level) { try { return t.create(level, EntitySpawnReason.LOAD); } catch (Throwable x) { return null; } }
	private static EntityType<?> stand(Entity e, EntityType<?> t) { // nothing it comes from can be seen: somebody of about its build
		String who = e instanceof AbstractArrow ? "arrow" : e instanceof Projectile ? "snowball" : !(e instanceof LivingEntity) ? null : t.getHeight() > t.getWidth() * 1.5f ? e instanceof Animal ? "llama" : "zombie" : t.getWidth() < 0.6f ? "rabbit" : e instanceof net.minecraft.world.entity.monster.Enemy ? "spider" : "cow"; return who == null ? null : BuiltInRegistries.ENTITY_TYPE.getValue(Identifier.withDefaultNamespace(who));
	}

	/** "T name title icon things..." for a tab of a mod, "A name number:thing ..." for what mods put into one of the game's own. A thing is written as it goes over the network. */
	private static void tabs(MinecraftServer server, Path dir) throws IOException {
		CreativeModeTabs.tryRebuildTabContents(server.getWorldData().enabledFeatures(), true, server.registryAccess()); StringBuilder o = new StringBuilder();
		for (CreativeModeTab t : BuiltInRegistries.CREATIVE_MODE_TAB) {
			Identifier id = BuiltInRegistries.CREATIVE_MODE_TAB.getKey(t); boolean own = ours(id); if (own && t.getType() != CreativeModeTab.Type.CATEGORY) continue; int at = 0; StringBuilder in = new StringBuilder();
			for (ItemStack s : t.getDisplayItems()) { if (!own) in.append('\t').append(sent(server, s)); else if (!ours(BuiltInRegistries.ITEM.getKey(s.getItem()))) in.append('\t').append(at).append(':').append(sent(server, s)); at++; }
			if (!own) o.append("T\t").append(id).append('\t').append(said(t.getDisplayName())).append('\t').append(sent(server, t.getIconItem())).append(in).append('\n'); else if (!in.isEmpty()) o.append("A\t").append(id.getPath()).append(in).append('\n');
		}
		Files.writeString(dir.resolve("mcmodtabs.txt"), o);
	}
	/** Fabric API lets server and game compare the versions of what their mods say to each other: name, version. */
	private static void versions(MinecraftServer server, Path dir) throws Exception {
		Map<?, ?> all; try { all = (Map<?, ?>) Class.forName("net.fabricmc.fabric.impl.modprotocol.ModProtocolManager").getField("LOCAL_MOD_PROTOCOLS_BY_ID").get(null); } catch (ClassNotFoundException e) { return; }
		StringBuilder o = new StringBuilder(); for (var e : all.entrySet()) o.append(e.getKey()).append('\t').append(e.getValue().getClass().getMethod("version").invoke(e.getValue())).append('\n'); Files.writeString(dir.resolve("mcmodversions.txt"), o);
	}
	/** Which list, number, name, how it is written (Written; "!": nobody knows). Lists: part of an item, particle, value of a creature. */
	private static void shapes(MinecraftServer server, Path dir) throws IOException {
		StringBuilder o = new StringBuilder(); for (var t : BuiltInRegistries.DATA_COMPONENT_TYPE) shape(o, "part", BuiltInRegistries.DATA_COMPONENT_TYPE.getId(t), BuiltInRegistries.DATA_COMPONENT_TYPE.getKey(t), t.streamCodec()); for (var t : BuiltInRegistries.PARTICLE_TYPE) shape(o, "particle", BuiltInRegistries.PARTICLE_TYPE.getId(t), BuiltInRegistries.PARTICLE_TYPE.getKey(t), t.streamCodec());
		for (int i = GAME_KINDS; ; i++) { var k = net.minecraft.network.syncher.EntityDataSerializers.getSerializer(i); if (k == null) break; shape(o, "value", i, Identifier.fromNamespaceAndPath("mods", "value_" + i), k.codec()); } Files.writeString(dir.resolve("mcmodshapes.txt"), o);
	}
	private static final int GAME_KINDS = 44; // so many kinds of values has the game itself
	private static void shape(StringBuilder o, String list, int number, Identifier id, net.minecraft.network.codec.StreamCodec<?, ?> how) { if (ours(id)) return; String s = Written.of(how); o.append(list).append('\t').append(number).append('\t').append(id).append('\t').append(s == null ? "!" : s).append('\n'); }
	private static String said(Component c) { return (c.getContents() instanceof TranslatableContents t ? "k" + t.getKey() : "s" + c.getString()).replaceAll("\\s", " "); }
	private static String sent(MinecraftServer server, ItemStack s) {
		RegistryFriendlyByteBuf b = new RegistryFriendlyByteBuf(io.netty.buffer.Unpooled.buffer(), server.registryAccess()); ItemStack.OPTIONAL_STREAM_CODEC.encode(b, s); byte[] all = new byte[b.readableBytes()]; b.readBytes(all); return Base64.getEncoder().encodeToString(all);
	}
}
