package mcunreal.shadow.door;

import mcunreal.shadow.*;
import net.minecraft.client.multiplayer.ClientLevel;
import net.minecraft.core.BlockPos;
import net.minecraft.core.registries.BuiltInRegistries;
import net.minecraft.util.RandomSource;
import net.minecraft.world.level.Level;
import net.minecraft.world.level.block.Block;
import net.minecraft.world.level.block.state.BlockState;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;

/** What blocks do for the eye and the ear, flames, bubbles, crackling: MCUnreal does it for Minecraft's blocks, here it counts for those of mods. */
@Mixin(ClientLevel.class)
abstract class BlockLifeDoor {
	@Redirect(method = "doAnimateTick", at = @At(value = "INVOKE", target = "Lnet/minecraft/world/level/block/Block;animateTick(Lnet/minecraft/world/level/block/state/BlockState;Lnet/minecraft/world/level/Level;Lnet/minecraft/core/BlockPos;Lnet/minecraft/util/RandomSource;)V"), require = 0)
	private void mcunreal$lives(Block b, BlockState s, Level l, BlockPos at, RandomSource luck) { Extras.byMod = Shadow.on() && !BuiltInRegistries.BLOCK.getKey(b).getNamespace().equals("minecraft"); try { b.animateTick(s, l, at, luck); } finally { Extras.byMod = false; } }
}
