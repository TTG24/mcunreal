package mcunreal;

import com.mojang.authlib.*;
import com.mojang.authlib.minecraft.*;
import com.mojang.authlib.services.*;
import java.io.File;
import java.lang.reflect.*;
import java.net.Proxy;
import java.util.Optional;
import java.util.function.Supplier;
import net.minecraft.SharedConstants;
import net.minecraft.server.Services;
import net.minecraft.server.players.*;

/**
 * Mojang's account services for the own server. Java's integrated server shares the client's. With "online-mode" they are made at once; without it only when the game first
 * asks for something (the skin of a player head by name), so that starting a world asks nobody. "mcunreal-services=false" (test runs) never makes them.
 */
final class OwnServices {
	static Services create(OwnServer.Settings settings, File folder) {
		if (settings.online && settings.services) return Services.create(discovery(), folder);
		Supplier<MinecraftServicesDiscoveryService> real = settings.services ? new Supplier<>() {
			private MinecraftServicesDiscoveryService made;
			@Override public synchronized MinecraftServicesDiscoveryService get() { if (this.made == null) this.made = discovery(); return this.made; }
		} : null;
		SessionService sessions = later(SessionService.class, real, MinecraftServicesDiscoveryService::createMinecraftSessionService);
		GameProfileRepository names = later(GameProfileRepository.class, real, MinecraftServicesDiscoveryService::createProfileRepository);
		UserNameToIdResolver cache = new CachedUserNameToIdResolver(names, new File(folder, "usercache.json"));
		return new Services(sessions, ServicesKeySet.EMPTY, names, cache, new ProfileResolver.Cached(sessions, cache));
	}

	private static MinecraftServicesDiscoveryService discovery() { return MinecraftServicesDiscoveryService.create(Proxy.NO_PROXY, SharedConstants.getCurrentVersion().id()); }

	/** An interface whose real object is made with the first call; without services every call answers nothing. */
	@SuppressWarnings("unchecked")
	private static <T> T later(Class<T> type, Supplier<MinecraftServicesDiscoveryService> real, java.util.function.Function<MinecraftServicesDiscoveryService, T> make) {
		return (T) Proxies.make(type, new InvocationHandler() {
			private T object;
			@Override
			public Object invoke(Object self, Method m, Object[] args) throws Throwable {
				if (m.getDeclaringClass() == Object.class) return switch (m.getName()) { case "equals" -> self == args[0]; case "hashCode" -> System.identityHashCode(self); default -> type.getSimpleName(); };
				if (real == null) { if (m.isDefault()) return InvocationHandler.invokeDefault(self, m, args); if (m.getReturnType() == Optional.class) return Optional.empty(); if (m.getName().equals("unpackTextures")) return MinecraftProfileTextures.EMPTY; return null; }
				synchronized (this) { if (this.object == null) this.object = make.apply(real.get()); }
				try { return m.invoke(this.object, args); } catch (InvocationTargetException e) { throw e.getCause(); }
			}
		});
	}

	private static final class Proxies { static Object make(Class<?> type, InvocationHandler h) { return java.lang.reflect.Proxy.newProxyInstance(type.getClassLoader(), new Class<?>[] { type }, h); } }
}
