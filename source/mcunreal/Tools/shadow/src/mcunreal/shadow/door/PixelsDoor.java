package mcunreal.shadow.door;

import com.mojang.blaze3d.platform.NativeImage;
import net.minecraft.client.renderer.texture.SpriteContents;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.*;

@Mixin(SpriteContents.class)
public interface PixelsDoor { @Accessor("originalImage") NativeImage mcunreal$image(); }
