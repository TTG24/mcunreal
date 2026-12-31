package mcunreal.shadow.door;

import net.minecraft.client.player.LocalPlayer;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** The player walks in MCUnreal: here they are only put where they are. */
@Mixin(LocalPlayer.class)
abstract class WalkDoor {
	@Inject(method = "tick()V", at = @At("HEAD")) private void mcunreal$before(CallbackInfo info) { if (mcunreal.shadow.Shadow.on()) mcunreal.shadow.Shadow.put((LocalPlayer) (Object) this); }
	@Inject(method = "tick()V", at = @At("TAIL")) private void mcunreal$after(CallbackInfo info) { if (mcunreal.shadow.Shadow.on()) mcunreal.shadow.Extras.tick(); if (mcunreal.shadow.Shadow.on()) mcunreal.shadow.Shadow.put((LocalPlayer) (Object) this); }
}
