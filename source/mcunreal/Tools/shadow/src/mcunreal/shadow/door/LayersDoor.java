package mcunreal.shadow.door;

import java.util.List;
import net.minecraft.client.renderer.entity.LivingEntityRenderer;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;

@Mixin(LivingEntityRenderer.class)
public interface LayersDoor { @Accessor("layers") List<?> mcunreal$layers(); }
