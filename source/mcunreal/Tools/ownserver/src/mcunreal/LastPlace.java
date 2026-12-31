package mcunreal;

import java.util.*;
import net.minecraft.core.*;
import net.minecraft.core.registries.Registries;
import net.minecraft.nbt.CompoundTag;
import net.minecraft.resources.*;
import net.minecraft.world.level.Level;
import org.jspecify.annotations.Nullable;

/** Where a saved player stands: "Pos" and "Dimension" of his file. */
final class LastPlace {
	record Place(ResourceKey<Level> world, BlockPos at) { }

	static @Nullable Place place(Optional<CompoundTag> file, HolderLookup.Provider lists) {
		CompoundTag t = file.orElse(null); if (t == null) return null; var at = t.getListOrEmpty("Pos"); Identifier world = Identifier.tryParse(t.getStringOr("Dimension", "")); if (at.size() != 3 || world == null) return null;
		return new Place(ResourceKey.create(Registries.DIMENSION, world), BlockPos.containing(at.getDoubleOr(0, 0), at.getDoubleOr(1, 0), at.getDoubleOr(2, 0)));
	}
}
