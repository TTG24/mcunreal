package mcunreal.shadow.door;

import net.minecraft.client.renderer.feature.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;

@Mixin(FeatureRenderDispatcher.class)
public interface RenderersDoor { @Accessor("featureRenderers") FeatureRendererMap mcunreal$all(); }
