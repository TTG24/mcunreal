package mcunreal;

import com.mojang.serialization.DynamicOps;
import java.lang.reflect.Method;
import net.minecraft.core.HolderLookup;
import net.minecraft.nbt.*;
import net.minecraft.resources.RegistryOps;
import net.minecraft.world.level.levelgen.WorldDimensions;

/** The few things a mod loader wants from whoever starts the server. Without one nothing happens. */
final class ServerDoorHooks {
	static final String LOADER = System.getProperty("mcunreal.loader", "");

	static void running(OwnServer server) { // Fabric asks for the running game by this way
		if (!LOADER.equals("fabric")) return; try { Method m = Class.forName("net.fabricmc.loader.impl.game.minecraft.Hooks").getMethod("setGameInstance", Object.class); m.invoke(null, server); } catch (ReflectiveOperationException e) { OwnServer.LOGGER.warn("Fabric does not know the running world: {}", e.toString()); }
	}

	/** A server of others may count the things of its mods in another order. Its list, as it came over the network, is given to Fabric API, which counts anew; the tables and a world of the player's own then have the server's numbers. */
	static void renumber() throws Exception {
		String file = System.getProperty("mcunreal.order", ""); if (file.isEmpty() || !LOADER.equals("fabric")) return; String at = "net.fabricmc.fabric.impl.registry.sync."; byte[] sent = java.nio.file.Files.readAllBytes(java.nio.file.Path.of(file));
		var codec = (net.minecraft.network.codec.StreamCodec<net.minecraft.network.FriendlyByteBuf, ?>) Class.forName(at + "packet.RegistrySyncPayload").getField("CODEC").get(null); Object list = codec.decode(new net.minecraft.network.FriendlyByteBuf(io.netty.buffer.Unpooled.wrappedBuffer(sent)));
		Class<?> can = Class.forName(at + "RemappableRegistry"), how = Class.forName(at + "RemappableRegistry$RemapMode"); Object theirs = how.getField("REMOTE").get(null); Method m = java.util.Arrays.stream(can.getMethods()).filter(x -> x.getParameterCount() == 2 && x.getParameterTypes()[1] == how).findFirst().orElseThrow();
		for (var e : ((java.util.Map<?, ?>) list.getClass().getMethod("registryMap").invoke(list)).entrySet()) { Object r = net.minecraft.core.registries.BuiltInRegistries.REGISTRY.getValue((net.minecraft.resources.Identifier) e.getKey()); if (r != null) m.invoke(r, e.getValue(), theirs); }
		OwnServer.LOGGER.info("The things of the mods have the numbers of the server that is played on");
	}

	/** NeoForge and Forge tell their mods about the server's start, and load the mods' settings by it. False: one of them does not want it to start. */
	static boolean start(OwnServer server, String call) {
		String of = switch (LOADER) { case "neoforge" -> "net.neoforged.neoforge"; case "forge" -> "net.minecraftforge"; default -> null; }; if (of == null) return true;
		try { return !Boolean.FALSE.equals(Class.forName(of + ".server.ServerLifecycleHooks").getMethod(call, net.minecraft.server.MinecraftServer.class).invoke(null, server)); }
		catch (java.lang.reflect.InvocationTargetException e) { throw new IllegalStateException("A mod stopped the start of the world", e.getCause()); } catch (ReflectiveOperationException e) { OwnServer.LOGGER.warn("{} was not told about the start: {}", LOADER, e.toString()); return true; }
	}

	/** NeoForge and Forge put worlds of mods into the list while it is read: so a new list goes through writing and reading once. */
	static WorldDimensions withModWorlds(WorldDimensions list, HolderLookup.Provider lists) {
		if (LOADER.isEmpty() || LOADER.equals("fabric")) return list; DynamicOps<Tag> how = RegistryOps.create(NbtOps.INSTANCE, lists);
		return WorldDimensions.CODEC.encoder().encodeStart(how, list).flatMap(t -> WorldDimensions.CODEC.decoder().parse(how, t)).resultOrPartial(OwnServer.LOGGER::error).orElse(list);
	}
}
