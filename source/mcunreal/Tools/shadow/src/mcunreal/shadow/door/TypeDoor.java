package mcunreal.shadow.door;

import net.minecraft.client.renderer.rendertype.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;

@Mixin(RenderType.class)
public interface TypeDoor { @Accessor("state") RenderSetup mcunreal$state(); @Accessor("nonOitPipeline") com.mojang.blaze3d.pipeline.RenderPipeline mcunreal$pipeline(); }
