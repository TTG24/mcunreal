package mcunreal.shadow.door;

import com.mojang.blaze3d.vertex.*;
import java.util.*;
import mcunreal.shadow.Shapes;
import net.minecraft.client.renderer.SubmitNodeCollector;
import net.minecraft.client.renderer.entity.LivingEntityRenderer;
import net.minecraft.client.renderer.entity.layers.RenderLayer;
import net.minecraft.client.renderer.entity.state.EntityRenderState;
import net.minecraft.client.renderer.feature.*;
import net.minecraft.client.renderer.rendertype.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;

/** What a mod adds to one of Minecraft's creatures: a layer. */
@Mixin(LivingEntityRenderer.class)
abstract class AddedDoor {
	@Redirect(method = "submit(Lnet/minecraft/client/renderer/entity/state/LivingEntityRenderState;Lcom/mojang/blaze3d/vertex/PoseStack;Lnet/minecraft/client/renderer/SubmitNodeCollector;Lnet/minecraft/client/renderer/state/level/CameraRenderState;)V", at = @At(value = "INVOKE", target = "Lnet/minecraft/client/renderer/entity/layers/RenderLayer;submit(Lcom/mojang/blaze3d/vertex/PoseStack;Lnet/minecraft/client/renderer/SubmitNodeCollector;ILnet/minecraft/client/renderer/entity/state/EntityRenderState;FF)V"), require = 0)
	@SuppressWarnings({ "unchecked", "rawtypes" }) private void mcunreal$layer(RenderLayer layer, PoseStack at, SubmitNodeCollector to, int light, EntityRenderState state, float yaw, float pitch) { if (!Shapes.onlyAdded) { layer.submit(at, to, light, state, yaw, pitch); return; } if (!Shapes.added(layer)) return; Shapes.inside = true; try { layer.submit(at, to, light, state, yaw, pitch); } finally { Shapes.inside = false; } }
}
