package mcunreal.shadow.door;

import mcunreal.shadow.Shadow;
import net.minecraft.client.gui.GuiGraphicsExtractor;
import net.minecraft.client.gui.screens.*;
import net.minecraft.client.gui.components.toasts.ToastManager;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(Screen.class)
abstract class PageDoor {
	@Inject(method = "extractRenderStateWithTooltipAndSubtitles", at = @At("HEAD"), cancellable = true) private void mcunreal$ours(GuiGraphicsExtractor g, CallbackInfo info) { if (Shadow.on() && !Shadow.foreign((Screen) (Object) this)) info.cancel(); }
}
@Mixin({ ToastManager.class, LoadingOverlay.class })
abstract class OverDoor { @Inject(method = "extractRenderState", at = @At("HEAD"), cancellable = true) private void mcunreal$ours(GuiGraphicsExtractor g, CallbackInfo info) { if (Shadow.on()) info.cancel(); } }
