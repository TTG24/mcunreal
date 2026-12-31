package mcunreal.shadow.door;

import mcunreal.shadow.*;
import net.minecraft.client.particle.*;
import net.minecraft.core.particles.ParticleOptions;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.*;
import org.spongepowered.asm.mixin.injection.callback.*;

/** Everything that flies: a mod's kind, or asked for by a mod. */
@Mixin(ParticleEngine.class)
abstract class MoteDoor {
	@Inject(method = "makeParticle", at = @At("RETURN")) private void mcunreal$made(ParticleOptions what, double x, double y, double z, double a, double b, double c, CallbackInfoReturnable<Particle> back) { if (Shadow.on()) Extras.made(what, back.getReturnValue()); }
	@Inject(method = "add(Lnet/minecraft/client/particle/Particle;)V", at = @At("HEAD")) private void mcunreal$added(Particle p, CallbackInfo info) { if (Shadow.on()) Extras.added(p); }
}
