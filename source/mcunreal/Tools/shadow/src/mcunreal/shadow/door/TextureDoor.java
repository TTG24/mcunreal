package mcunreal.shadow.door;

import com.mojang.renderpearl.api.textures.GpuTexture;
import com.mojang.renderpearl.frontend.FrontendGpuDevice;
import mcunreal.shadow.Shadow;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;

/** Every picture may be read back: MCUnreal draws with it as well. */
@Mixin(FrontendGpuDevice.class)
abstract class TextureDoor {
	@ModifyVariable(method = { "createTexture(Ljava/util/function/Supplier;ILcom/mojang/renderpearl/api/GpuFormat;IIII)Lcom/mojang/renderpearl/api/textures/GpuTexture;", "createTexture(Ljava/lang/String;ILcom/mojang/renderpearl/api/GpuFormat;IIII)Lcom/mojang/renderpearl/api/textures/GpuTexture;" }, at = @At("HEAD"), argsOnly = true, ordinal = 0) private int mcunreal$readable(int usage) { return Shadow.on() ? usage | GpuTexture.USAGE_COPY_SRC : usage; }
}
