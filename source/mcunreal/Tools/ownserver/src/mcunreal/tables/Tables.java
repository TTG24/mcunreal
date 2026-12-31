package mcunreal.tables;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.util.*;
import net.minecraft.core.*;
import net.minecraft.core.component.DataComponents;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.resources.Identifier;
import net.minecraft.world.item.*;
import net.minecraft.world.level.EmptyBlockGetter;
import net.minecraft.world.level.block.*;
import net.minecraft.world.level.block.state.BlockState;
import net.minecraft.world.level.block.state.properties.*;
import net.minecraft.world.phys.shapes.*;

/**
 * What the game has to know about blocks and items when mods have added some: the same tables that the launcher makes from the plain game, made inside the mod loader after the mods were loaded.
 * The numbers of the game's own blocks and items stay as they are; those of mods come after them. "ready.txt" is written last.
 */
public final class Tables {
	/** "stone", but "somemod:ruby_ore". */
	public static String name(Identifier id) { return id.getNamespace().equals("minecraft") ? id.getPath() : id.toString(); }

	private interface Maker { void main(String[] a) throws Exception; }
	private static void make(String what, Maker m, Path... to) { try { m.main(Arrays.stream(to).map(Path::toString).toArray(String[]::new)); } catch (Throwable t) { System.out.println("MCOWN TABLEFAILED\t" + what + "\t" + t); t.printStackTrace(System.out); } }

	public static void write(Path dir) throws IOException {
		Files.createDirectories(dir); Files.deleteIfExists(dir.resolve("ready.txt")); int first = firstOfMods();
		make("physics", DumpPhysics::main, dir.resolve("mcphysics.bin")); make("facts", DumpBlockFacts::main, dir.resolve("mcblockfacts.bin")); make("sounds", DumpBlockSounds::main, dir.resolve("mcblocksounds.bin"), dir.resolve("mcblocksoundsets.txt")); make("light", DumpLight::main, dir.resolve("mclight.bin"));
		make("rules", DumpGameplay::main, dir.resolve("mcgameplay.bin")); make("use", DumpItemUse::main, dir.resolve("mcitemuse.bin")); make("items", DumpItemDefaults::main, dir.resolve("mcitemdefaults.txt")); states(dir, first); items(dir); effects(dir);
		Files.writeString(dir.resolve("ready.txt"), Block.BLOCK_STATE_REGISTRY.size() + " " + first + " " + BuiltInRegistries.ITEM.size() + "\n"); System.out.println("MCOWN TABLES\t" + (Block.BLOCK_STATE_REGISTRY.size() - first) + "\t" + dir);
	}

	private static int firstOfMods() { int first = Block.BLOCK_STATE_REGISTRY.size(); for (Block b : BuiltInRegistries.BLOCK) if (!BuiltInRegistries.BLOCK.getKey(b).getNamespace().equals("minecraft")) for (BlockState s : b.getStateDefinition().getPossibleStates()) first = Math.min(first, Block.getId(s)); return first; }

	private static void items(Path dir) throws IOException { // number, name, how many in a stack, how much wear it stands, how rare
		StringBuilder o = new StringBuilder(); for (Item i : BuiltInRegistries.ITEM) { Identifier id = BuiltInRegistries.ITEM.getKey(i); if (id.getNamespace().equals("minecraft")) continue; var c = i.components(); o.append(BuiltInRegistries.ITEM.getId(i)).append('\t').append(id).append('\t').append(c.getOrDefault(DataComponents.MAX_STACK_SIZE, 64)).append('\t').append(c.getOrDefault(DataComponents.MAX_DAMAGE, 0)).append('\t').append(c.getOrDefault(DataComponents.RARITY, Rarity.COMMON).ordinal()).append('\n'); }
		Files.writeString(dir.resolve("mcmoditems.txt"), o);
	}

	private static void effects(Path dir) throws IOException { // number, name, good, colour
		StringBuilder o = new StringBuilder(); for (var e : BuiltInRegistries.MOB_EFFECT) { Identifier id = BuiltInRegistries.MOB_EFFECT.getKey(e); if (!id.getNamespace().equals("minecraft")) o.append(BuiltInRegistries.MOB_EFFECT.getId(e)).append('\t').append(id).append('\t').append(e.isBeneficial() ? 1 : 0).append('\t').append(e.getColor() & 0xFFFFFF).append('\n'); }
		Files.writeString(dir.resolve("mcmodeffects.txt"), o);
	}

	private static final class Row { final ByteArrayOutputStream b = new ByteArrayOutputStream(); Row put(int... v) { for (int x : v) this.b.write(x); return this; } Row two(int v) { return this.put(v, v >> 8); } Row four(int v) { return this.two(v).two(v >> 16); } Row real(float v) { return this.four(Float.floatToIntBits(v)); } }
	private interface Ask<T> { T get() throws Exception; }
	private static <T> T or(T otherwise, Ask<T> ask) { try { return ask.get(); } catch (Throwable t) { return otherwise; } } // some blocks want to know where they are

	private static void states(Path dir, int first) throws IOException {
		StringBuilder names = new StringBuilder(); int count = Block.BLOCK_STATE_REGISTRY.size(); Row o = new Row(); for (byte c : "MCX1".getBytes(StandardCharsets.US_ASCII)) o.put(c); o.four(first).four(count - first);
		for (int i = 0; i < count; i++) {
			BlockState s = Block.stateById(i); Block b = s.getBlock(); names.append(i).append('\t').append(BuiltInRegistries.BLOCK.getId(b)).append('\t').append(BuiltInRegistries.BLOCK.getKey(b)).append('\t').append(s).append('\n'); if (i < first) continue;
			BlockGetterAt at = new BlockGetterAt(); boolean model = s.getRenderShape() == RenderShape.MODEL, solid = s.isSolidRender(), full = or(false, () -> s.isCollisionShapeFullBlock(at.world, at.pos)); var fluid = s.getFluidState();
			int sides = 0; for (Direction d : Direction.values()) if (s.canOcclude() && or(false, () -> Block.isShapeFullBlock(s.getFaceOcclusionShape(d)))) sides |= 1 << d.get3DDataValue(); boolean clear = b instanceof HalfTransparentBlock || b instanceof LeavesBlock; int hold = 0; BooleanProperty[] ways = { BlockStateProperties.NORTH, BlockStateProperties.SOUTH, BlockStateProperties.WEST, BlockStateProperties.EAST }; for (int w = 0; w < 4; w++) if (s.hasProperty(ways[w]) && s.getValue(ways[w])) hold |= 1 << w;
			o.put((full ? 1 : 0) | (s.emissiveRendering() ? 2 : 0) | (s.isLightPermeable() ? 4 : 0) | (solid ? 8 : 0) | (s.isAir() ? 16 : 0) | (s.isSolid() ? 32 : 0) | (clear ? 64 : 0), s.getLightEmission()).real(or(1f, () -> s.getShadeBrightness(at.world, at.pos))).put(sides, s.hasOffsetFunction() ? 1 : 0, b instanceof IceBlock ? 2 : b instanceof HalfTransparentBlock ? 1 : b instanceof IronBarsBlock ? 3 : 0, hold).two(BuiltInRegistries.BLOCK.getId(b));
			o.put(fluid.isEmpty() ? 0 : BuiltInRegistries.FLUID.getKey(fluid.getType()).getPath().contains("lava") ? 2 : 1, fluid.getAmount(), !fluid.isEmpty() && fluid.isFalling() ? 1 : 0); // what looks like neither is drawn as water
			o.put((s.canOcclude() ? 1 : 0) | (sides == 63 ? 2 : sides != 0 ? 4 : 0) | (fluid.isEmpty() ? 0 : 16) | (model ? 0 : 32) | (or(false, s::isLightPermeable) ? 64 : 0) | (s.isAir() ? 128 : 0), b instanceof LeavesBlock ? 64 : 0);
		}
		Files.writeString(dir.resolve("blockstatedump.tsv"), names); Files.write(dir.resolve("mcmodstates.bin"), o.b.toByteArray());
	}
	private static final class BlockGetterAt { final EmptyBlockGetter world = EmptyBlockGetter.INSTANCE; final BlockPos pos = BlockPos.ZERO; }
}
