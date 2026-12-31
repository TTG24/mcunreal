package mcunreal.tables;

import com.mojang.serialization.Codec;
import java.lang.reflect.Field;
import java.util.*;
import java.util.function.Function;
import net.minecraft.core.*;
import net.minecraft.core.component.*;
import net.minecraft.core.registries.Registries;
import net.minecraft.network.chat.ComponentSerialization;
import net.minecraft.network.codec.*;
import net.minecraft.resources.Identifier;
import net.minecraft.sounds.SoundEvent;
import net.minecraft.util.ByIdMap;
import net.minecraft.world.item.*;

/**
 * How the values of mods are written on the network, as a word that the game can follow without the mod (Net/MCStacks.cpp reads the same letters). Mods put their codecs together from Minecraft's pieces, and the pieces say what they are made of.
 * v V: numbers of changing length; b i d: 1, 4, 8 bytes; u: a text; t: a tag; l: bytes with their number before them; s: a sound; h: a list or a tag of registry things; k: an item; p: the parts of an item; ?: maybe; *: several; o: a number, 0 is followed by the thing itself; y: one of two; ( ): together.
 */
public final class Written {
	private static final Map<Object, String> KNOWN = new IdentityHashMap<>(); private static final Map<Class<?>, Function<Object, String>> MADE = new HashMap<>();
	private static final int FEW = 64, DEEP = 24;

	static {
		Object[] all = { ByteBufCodecs.BOOL, "b", ByteBufCodecs.BYTE, "b", ByteBufCodecs.ROTATION_BYTE, "b", ByteBufCodecs.SHORT, "bb", ByteBufCodecs.UNSIGNED_SHORT, "bb", ByteBufCodecs.INT, "i", ByteBufCodecs.FLOAT, "i", ByteBufCodecs.LONG, "d", ByteBufCodecs.DOUBLE, "d", ByteBufCodecs.VAR_INT, "v", ByteBufCodecs.OPTIONAL_VAR_INT, "v",
			ByteBufCodecs.CONTAINER_ID, "v", ByteBufCodecs.VAR_LONG, "V", ByteBufCodecs.STRING_UTF8, "u", ByteBufCodecs.PLAYER_NAME, "u", ByteBufCodecs.BYTE_ARRAY, "l", ByteBufCodecs.LONG_ARRAY, "*d", ByteBufCodecs.BIT_SET, "*d", ByteBufCodecs.TAG, "t", ByteBufCodecs.TRUSTED_TAG, "t", ByteBufCodecs.COMPOUND_TAG, "t",
			ByteBufCodecs.TRUSTED_COMPOUND_TAG, "t", ByteBufCodecs.OPTIONAL_COMPOUND_TAG, "t", ByteBufCodecs.VECTOR3F, "iii", ByteBufCodecs.QUATERNIONF, "iiii", ByteBufCodecs.RGB_COLOR, "bbb", Identifier.STREAM_CODEC, "u", BlockPos.STREAM_CODEC, "d", UUIDUtil.STREAM_CODEC, "dd", net.minecraft.world.phys.Vec3.STREAM_CODEC, "ddd",
			ComponentSerialization.STREAM_CODEC, "t", ComponentSerialization.TRUSTED_STREAM_CODEC, "t", SoundEvent.STREAM_CODEC, "s", ItemStack.STREAM_CODEC, "k", ItemStack.OPTIONAL_STREAM_CODEC, "k", DataComponentPatch.STREAM_CODEC, "p" };
		for (int i = 0; i < all.length; i += 2) KNOWN.put(all[i], (String) all[i + 1]); StreamCodec<io.netty.buffer.ByteBuf, Integer> n = ByteBufCodecs.VAR_INT;
		made(ByteBufCodecs.optional(n), c -> "?" + one(c, "val$original")); made(ByteBufCodecs.collection(ArrayList::new, n), c -> "*" + one(c, "val$elementCodec")); made(ByteBufCodecs.<io.netty.buffer.ByteBuf, Integer, List<Integer>>fixedSizeCollection(ArrayList::new, n, 2), c -> times(one(c, "val$elementCodec"), (Integer) field(c, "val$size")));
		made(ByteBufCodecs.map(HashMap::new, n, n), c -> "*(" + one(c, "val$keyCodec") + one(c, "val$valueCodec") + ")"); made(ByteBufCodecs.either(n, n), c -> "y" + one(c, "val$leftCodec") + one(c, "val$rightCodec")); made(ByteBufCodecs.<Integer>idMapper(i -> i, i -> i), c -> "v"); made(ByteBufCodecs.enumCodec(Rarity.class, Enum::ordinal), c -> "v"); made(ByteBufCodecs.sparseEnumCodec(Rarity.class, Enum::ordinal, Rarity.COMMON), c -> "v");
		made(ByteBufCodecs.registry(Registries.ITEM), c -> "v"); made(ByteBufCodecs.holderRegistry(Registries.ITEM), c -> "v"); made(ByteBufCodecs.holder(Registries.SOUND_EVENT, SoundEvent.DIRECT_STREAM_CODEC), c -> "o" + one(c, "val$directCodec")); made(ByteBufCodecs.holderSet(Registries.ITEM), c -> "h"); made(ByteBufCodecs.stringUtf8(9), c -> "u"); made(ByteBufCodecs.byteArray(9), c -> "l");
		made(ByteBufCodecs.fixedSizeByteArray(2), c -> times("b", (Integer) field(c, "val$size"))); made(ByteBufCodecs.fixedBitSet(9), c -> times("b", ((Integer) field(c, "val$size") + 7) / 8)); made(ByteBufCodecs.fromCodec(Codec.INT, net.minecraft.nbt.NbtAccounter::defaultQuota), c -> "t"); made(ByteBufCodecs.fromCodecWithRegistries(Codec.INT), c -> "t"); made(ByteBufCodecs.fromCodecTrusted(Codec.INT), c -> "t"); made(ByteBufCodecs.fromCodecWithRegistriesTrusted(Codec.INT), c -> "t");
		made(n.apply(ByteBufCodecs.lengthPrefixed(9)), c -> "l"); made(StreamCodec.unit(1), c -> ""); made(n.map(i -> i, i -> i), c -> of(field(c, "this$0"), 0)); made(n.mapStream(b -> (io.netty.buffer.ByteBuf) b), c -> of(field(c, "this$0"), 0));
	}
	private static void made(Object sample, Function<Object, String> how) { MADE.putIfAbsent(sample.getClass(), how); }
	private static final class Unknown extends RuntimeException { Unknown() { super(null, null, false, false); } }
	private static final ThreadLocal<Integer> depth = ThreadLocal.withInitial(() -> 0);

	private static Object field(Object o, String name) { try { Field f = o.getClass().getDeclaredField(name); f.setAccessible(true); return f.get(o); } catch (ReflectiveOperationException | RuntimeException e) { throw new Unknown(); } }
	private static String one(Object o, String name) { return "(" + of(field(o, name), 0) + ")"; }
	private static String times(String s, int n) { if (n < 0 || n > FEW) throw new Unknown(); return s.repeat(n); }

	private static String of(Object codec, int none) {
		String k = KNOWN.get(codec); if (k != null) return k; if (codec == null || depth.get() > DEEP) throw new Unknown(); depth.set(depth.get() + 1);
		try {
			Function<Object, String> how = MADE.get(codec.getClass()); if (how != null) return how.apply(codec); StringBuilder all = new StringBuilder(); int n = 1;
			for (; ; n++) { Object part; try { part = field(codec, "val$codec" + n); } catch (Unknown e) { break; } if (!(part instanceof StreamCodec)) throw new Unknown(); all.append(of(part, 0)); } if (n == 1) throw new Unknown(); return all.toString();
		} finally { depth.set(depth.get() - 1); }
	}
	/** null: it is written by hand, nobody can tell how. */
	public static String of(StreamCodec<?, ?> codec) { try { return of(codec, 0); } catch (Unknown | StackOverflowError e) { return null; } }
}
