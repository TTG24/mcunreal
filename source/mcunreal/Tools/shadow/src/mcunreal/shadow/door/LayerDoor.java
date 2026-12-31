package mcunreal.shadow.door;

import net.minecraft.client.renderer.item.ItemStackRenderState;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;

@Mixin(ItemStackRenderState.class)
public interface LayerDoor {
	@Accessor("layers") ItemStackRenderState.LayerRenderState[] mcunreal$layers();
}
