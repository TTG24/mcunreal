import com.google.gson.*;
import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import net.minecraft.core.component.*;
import net.minecraft.core.registries.*;
import net.minecraft.server.Bootstrap;
import net.minecraft.world.entity.EquipmentSlot;
import net.minecraft.world.entity.ai.attributes.*;
import net.minecraft.world.item.*;
import net.minecraft.world.item.component.*;

/** How each item's default stack is held, swung and used: Little endian, read by Player/MCHand.cpp:
 *  'MCH1' | i32 nItems { u8 useAnimation, i32 useDuration, u8 attackSwingType, i32 attackSwingTicks, u8 interactSwingType, i32 interactSwingTicks, f32 swapAnimationScale, f32 attackSpeed (player base 4 + main hand modifiers), f32 minimumAttackCharge,
 *    u8 flags (1 hand animation on swap, 2 piercing weapon, 4 ShieldItem, 8 custom attack range, 16 kinetic weapon, bits 6-7 rarity), if 16: i32 contactCooldown, delay, i32 maxTicks[3] dismount/knockback/damage (-1 none), f32 forwardMovement } */
public class DumpItemUse {
	static JsonObject json(String p) throws Exception { try (InputStream in = DumpItemUse.class.getResourceAsStream(p)) { return in == null ? null : JsonParser.parseString(new String(in.readAllBytes(), StandardCharsets.UTF_8)).getAsJsonObject(); } }
	public static void main(String[] a) throws Exception {
		net.minecraft.SharedConstants.tryDetectVersion(); Bootstrap.bootStrap();
		var lookup = net.minecraft.data.registries.VanillaRegistries.createReloadableLookup(net.minecraft.data.registries.VanillaRegistries.createWorldLookup());
		BuiltInRegistries.DATA_COMPONENT_INITIALIZERS.build(lookup).forEach(p -> p.apply());
		ByteBuffer o = ByteBuffer.allocate(1 << 20).order(ByteOrder.LITTLE_ENDIAN); o.put("MCH1".getBytes(StandardCharsets.US_ASCII)).putInt(BuiltInRegistries.ITEM.size()); Map<String, Integer> anims = new TreeMap<>(), swings = new TreeMap<>(); List<String> odd = new ArrayList<>();
		for (Item it : BuiltInRegistries.ITEM) {
			ItemStack st = new ItemStack(it); String n = BuiltInRegistries.ITEM.getKey(it).getPath(); ItemUseAnimation u = st.getUseAnimation(); int dur; try { dur = st.getUseDuration(null); } catch (Throwable t) { dur = 72000; odd.add(n + " duration " + t); }
			SwingAnimation at = st.getAttackAnimation(), in = st.getInteractAnimation(); var id = st.get(DataComponents.ITEM_MODEL); JsonObject j = id == null ? null : json("/assets/minecraft/items/" + id.getPath() + ".json");
			boolean anim = j == null || !j.has("hand_animation_on_swap") || j.get("hand_animation_on_swap").getAsBoolean(); float scale = j == null || !j.has("swap_animation_scale") ? 1 : j.get("swap_animation_scale").getAsFloat();
			double[] v = { 4, 0, 1 }; ItemAttributeModifiers mods = st.getOrDefault(DataComponents.ATTRIBUTE_MODIFIERS, ItemAttributeModifiers.EMPTY);
			mods.forEach(EquipmentSlot.MAINHAND, (at2, m) -> { if (at2.equals(Attributes.ATTACK_SPEED)) switch (m.operation()) { case ADD_VALUE -> v[0] += m.amount(); case ADD_MULTIPLIED_BASE -> v[1] += m.amount(); default -> v[2] *= 1 + m.amount(); } });
			KineticWeapon k = st.get(DataComponents.KINETIC_WEAPON);
			int f = (anim ? 1 : 0) | (st.has(DataComponents.PIERCING_WEAPON) ? 2 : 0) | (it instanceof ShieldItem ? 4 : 0) | (st.has(DataComponents.ATTACK_RANGE) ? 8 : 0) | (k != null ? 16 : 0) | st.getOrDefault(DataComponents.RARITY, Rarity.COMMON).ordinal() << 6;
			o.put((byte) u.getId()).putInt(dur).put((byte) at.type().ordinal()).putInt(at.duration()).put((byte) in.type().ordinal()).putInt(in.duration()).putFloat(scale).putFloat((float) (v[0] * (1 + v[1]) * v[2])).putFloat(st.getOrDefault(DataComponents.MINIMUM_ATTACK_CHARGE, 0.0F)).put((byte) f);
			if (k != null) { o.putInt(k.contactCooldownTicks()).putInt(k.delayTicks()); for (var c : List.of(k.dismountConditions(), k.knockbackConditions(), k.damageConditions())) o.putInt(c.isPresent() ? c.get().maxDurationTicks() : -1); o.putFloat(k.forwardMovement()); }
			anims.merge(u.name(), 1, Integer::sum); swings.merge(at + "/" + in, 1, Integer::sum); if (scale != 1 || !anim) odd.add(n + " scale " + scale + " anim " + anim); if (n.matches("diamond_(sword|axe|pickaxe|spear)|mace|trident")) odd.add(n + " speed " + v[0]);
		}
		Files.write(Path.of(a[0]), Arrays.copyOf(o.array(), o.position())); System.out.println(anims + "\n" + swings + "\n" + odd + "\nbytes " + o.position());
	}
}
