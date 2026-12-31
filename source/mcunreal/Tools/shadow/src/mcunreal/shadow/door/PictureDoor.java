package mcunreal.shadow.door;

import com.mojang.blaze3d.pipeline.RenderTarget;
import com.mojang.blaze3d.systems.RenderSystem;
import net.minecraft.client.renderer.GameRenderer;
import org.joml.Vector4f;
import org.spongepowered.asm.mixin.*;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

/** The world is MCUnreal's: here it is neither drawn nor blurred. The picture begins as nothing at all. */
@Mixin(GameRenderer.class)
abstract class PictureDoor {
	@Shadow @Final private RenderTarget mainRenderTarget;
	@Inject(method = "render()V", at = @At("HEAD")) private void mcunreal$empty(CallbackInfo info) { if (mcunreal.shadow.Shadow.on() && this.mainRenderTarget.getColorTexture() != null) RenderSystem.getDevice().createCommandEncoder().clearColorAndDepthTextures(this.mainRenderTarget.getColorTexture(), new Vector4f(0), this.mainRenderTarget.getDepthTexture(), 0.0); }
	@Inject(method = "renderLevel()V", at = @At("HEAD"), cancellable = true) private void mcunreal$noWorld(CallbackInfo info) { if (mcunreal.shadow.Shadow.on()) info.cancel(); }
	@Inject(method = "processBlurEffect()V", at = @At("HEAD"), cancellable = true) private void mcunreal$noBlur(CallbackInfo info) { if (mcunreal.shadow.Shadow.on()) info.cancel(); }
	@Inject(method = "render()V", at = @At("TAIL")) private void mcunreal$take(CallbackInfo info) { if (mcunreal.shadow.Shadow.on()) mcunreal.shadow.Shadow.picture(this.mainRenderTarget); }
}
