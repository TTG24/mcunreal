package mcunreal.shadow.door;

import com.mojang.blaze3d.vertex.VertexConsumer;
import mcunreal.shadow.Shapes;
import net.minecraft.client.renderer.feature.RenderTypeFeatureRenderer;
import net.minecraft.client.renderer.rendertype.RenderType;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfoReturnable;

/** Where Minecraft's drawers ask for somebody who takes their corners. */
@Mixin(RenderTypeFeatureRenderer.class)
abstract class CornerDoor { @Inject(method = "getVertexBuilder", at = @At("HEAD"), cancellable = true) private void mcunreal$take(RenderType type, CallbackInfoReturnable<VertexConsumer> back) { if (Shapes.faces != null) back.setReturnValue(Shapes.faces.take(type)); } }
