package mcunreal;

import java.util.*;
import net.minecraft.core.component.*;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.nbt.*;
import net.minecraft.network.RegistryFriendlyByteBuf;
import net.minecraft.resources.*;
import net.minecraft.world.item.component.CustomData;

/** Values that mods keep on items and write by hand cannot be read without the mod. In the player's own world they travel inside of "custom data", which every game passes on as it is, and come out again when the item is sent back. */
public final class HiddenParts {
	private static final String KEY = "mcunreal_hidden"; private static final boolean ON = System.getProperty("mcunreal.loader") != null; private static Set<DataComponentType<?>> strange; // written by hand

	private static synchronized Set<DataComponentType<?>> strange() {
		if (strange == null) { Set<DataComponentType<?>> s = Collections.newSetFromMap(new IdentityHashMap<>()); for (DataComponentType<?> t : BuiltInRegistries.DATA_COMPONENT_TYPE) { Identifier id = BuiltInRegistries.DATA_COMPONENT_TYPE.getKey(t); if (id != null && !id.getNamespace().equals("minecraft") && mcunreal.tables.Written.of(t.streamCodec()) == null) s.add(t); } strange = s; } return strange;
	}
	public static DataComponentPatch hide(RegistryFriendlyByteBuf to, DataComponentPatch p) {
		if (!ON || p.isEmpty() || strange().isEmpty()) return p; var parts = p.split(); DataComponentPatch.Builder rest = DataComponentPatch.builder(), them = DataComponentPatch.builder(); boolean any = false, keep = false;
		for (TypedDataComponent<?> t : parts.added()) if (!strange.contains(t.type())) { if (t.type() != DataComponents.CUSTOM_DATA) rest.set(t); } else { any = true; if (!t.type().isTransient()) { keep = true; them.set(t); } }
		for (DataComponentType<?> t : parts.removed()) if (strange.contains(t)) any = true; else rest.remove(t); if (!any) return p;
		CustomData had = parts.added().get(DataComponents.CUSTOM_DATA); CompoundTag data = had == null ? new CompoundTag() : had.copyTag(); if (keep) DataComponentPatch.CODEC.encodeStart(to.registries().createSerializationContext(NbtOps.INSTANCE), them.build()).result().ifPresent(tag -> data.put(KEY, tag));
		if (!data.isEmpty()) rest.set(DataComponents.CUSTOM_DATA, CustomData.of(data)); return rest.build();
	}
	public static DataComponentPatch show(RegistryFriendlyByteBuf from, DataComponentPatch p) {
		if (!ON || p.isEmpty() || strange().isEmpty()) return p; var parts = p.split(); CustomData had = parts.added().get(DataComponents.CUSTOM_DATA); if (had == null) return p; CompoundTag data = had.copyTag(); Tag tag = data.get(KEY); if (tag == null) return p; data.remove(KEY);
		DataComponentPatch.Builder all = DataComponentPatch.builder(); for (TypedDataComponent<?> t : parts.added()) if (t.type() != DataComponents.CUSTOM_DATA) all.set(t); for (DataComponentType<?> t : parts.removed()) all.remove(t); if (!data.isEmpty()) all.set(DataComponents.CUSTOM_DATA, CustomData.of(data));
		DataComponentPatch.CODEC.parse(from.registries().createSerializationContext(NbtOps.INSTANCE), tag).result().ifPresent(them -> { for (TypedDataComponent<?> t : them.split().added()) if (strange.contains(t.type())) all.set(t); }); return all.build(); // nothing else can be brought in this way
	}
}
