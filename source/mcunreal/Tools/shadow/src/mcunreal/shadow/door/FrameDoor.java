package mcunreal.shadow.door;

import mcunreal.shadow.Shadow;
import net.minecraft.client.Minecraft;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(Minecraft.class)
abstract class FrameDoor {
	@Inject(method = "renderFrame", at = @At("HEAD")) private void mcunreal$frame(boolean tick, CallbackInfo info) { if (Shadow.on()) Shadow.frame(); }
	@Inject(method = "showWindow", at = @At("HEAD"), cancellable = true) private void mcunreal$noWindow(CallbackInfo info) { if (Shadow.on()) info.cancel(); }
}
