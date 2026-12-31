package mcunreal;

import com.google.common.collect.ImmutableMultimap;
import com.mojang.authlib.properties.Property;
import com.mojang.authlib.properties.PropertyMap;
import com.mojang.authlib.GameProfile;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import net.minecraft.core.UUIDUtil;
import net.minecraft.server.dedicated.DedicatedServerProperties;
import org.jspecify.annotations.Nullable;

/** What the game has written into server.properties for the world it wants to open: Minecraft's own names for a new world, "mcunreal-..." for the rest. It is only read. */
final class OwnSettings {
	final Path file; final DedicatedServerProperties world; private final Properties all = new Properties();
	final String owner; final boolean online, services, stopWithInput; final @Nullable Boolean commands;
	volatile int view, simulation; volatile double creatures; volatile boolean waitForDisk; // these change while the world runs: the options of the player

	OwnSettings(Path file) throws IOException {
		this.file = file; try (Reader r = Files.newBufferedReader(file, StandardCharsets.UTF_8)) { this.all.load(r); }
		this.world = new DedicatedServerProperties(this.all); this.owner = this.text("owner", "Player"); this.online = this.world.onlineMode; this.services = this.is("services", true); this.stopWithInput = this.is("stop-with-input", false);
		String c = this.text("allow-commands", ""); this.commands = c.isEmpty() ? null : Boolean.valueOf(c); this.view = this.world.viewDistance.get(); this.simulation = this.world.simulationDistance.get(); this.waitForDisk = this.world.syncChunkWrites; this.creatures = Double.parseDouble(this.text("entity-distance-scaling", "1"));
	}

	String text(String name, String otherwise) { return this.all.getProperty("mcunreal-" + name, otherwise); }
	private boolean is(String name, boolean otherwise) { return Boolean.parseBoolean(this.text(name, String.valueOf(otherwise))); }
	GameProfile profile() { // with the skin of the account, so that the owner and guests see it. The id stays the one the inventories are kept under
		String id = this.text("owner-id", ""), skin = this.text("owner-textures", ""), signature = this.text("owner-signature", ""); GameProfile plain = id.isEmpty() ? UUIDUtil.createOfflineProfile(this.owner) : new GameProfile(UUID.fromString(id), this.owner); if (skin.isEmpty()) return plain;
		return new GameProfile(plain.id(), plain.name(), new PropertyMap(ImmutableMultimap.of("textures", new Property("textures", skin, signature.isEmpty() ? null : signature))));
	}
}
