package mcunreal.shadow.door;

import java.util.List;
import net.minecraft.client.renderer.texture.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;

@Mixin(TextureAtlas.class)
public interface SpritesDoor { @Accessor("sprites") List<TextureAtlasSprite> mcunreal$sprites(); }
