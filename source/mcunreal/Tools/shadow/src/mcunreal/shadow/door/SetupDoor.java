package mcunreal.shadow.door;

import java.util.Map;
import net.minecraft.client.renderer.rendertype.RenderSetup;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;

@Mixin(RenderSetup.class)
public interface SetupDoor { @Accessor("textures") Map<String, ?> mcunreal$textures(); @Accessor("useLightmap") boolean mcunreal$lit(); }
