package mcunreal.shadow.door;

import java.util.List;
import net.minecraft.client.renderer.feature.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;

@Mixin(RenderTypeFeatureRenderer.class)
public interface FeatureDoor { @Invoker("buildGroup") void mcunreal$build(FeatureFrameContext context, List<?> nodes); }
