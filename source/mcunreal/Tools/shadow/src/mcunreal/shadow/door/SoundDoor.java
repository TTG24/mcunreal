package mcunreal.shadow.door;

import mcunreal.shadow.*;
import net.minecraft.client.resources.sounds.*;
import net.minecraft.client.sounds.*;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.*;

/** Nothing sounds here: what mods want to be heard, MCUnreal plays. */
@Mixin(SoundManager.class)
abstract class SoundDoor {
	@Inject(method = "play", at = @At("HEAD")) private void mcunreal$play(SoundInstance s, CallbackInfoReturnable<SoundEngine.PlayResult> back) { if (Shadow.on()) Extras.play(s, false); }
	@Inject(method = "playDelayed", at = @At("HEAD")) private void mcunreal$later(SoundInstance s, int ticks, CallbackInfo info) { if (Shadow.on()) Extras.play(s, false); }
	@Inject(method = "queueTickingSound", at = @At("HEAD")) private void mcunreal$next(TickableSoundInstance s, CallbackInfo info) { if (Shadow.on()) Extras.play(s, true); }
	@Inject(method = "stop(Lnet/minecraft/client/resources/sounds/SoundInstance;)V", at = @At("HEAD")) private void mcunreal$stop(SoundInstance s, CallbackInfo info) { if (Shadow.on()) Extras.stop(s); }
}
