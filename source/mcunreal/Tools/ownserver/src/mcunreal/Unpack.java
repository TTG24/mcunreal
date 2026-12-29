package mcunreal;

import java.io.*;
import java.nio.charset.StandardCharsets;
import java.nio.file.*;
import java.security.*;
import java.util.*;
import java.util.zip.*;

/** Takes the server and its libraries out of Mojang's official server jar, as net.minecraft.bundler.Main does, but starts nothing: Unpack server.jar folder. Writes the class path to folder/classpath.txt last. */
public final class Unpack {
	public static void main(String[] args) throws Exception {
		Path to = Path.of(args[1]).toAbsolutePath(); StringBuilder all = new StringBuilder();
		try (ZipFile zip = new ZipFile(args[0])) {
			for (String kind : List.of("versions", "libraries")) for (String line : new String(read(zip, "META-INF/" + kind + ".list"), StandardCharsets.UTF_8).split("\n")) {
				if (line.isBlank()) continue;
				String[] f = line.strip().split("\t"); Path file = to.resolve(kind).resolve(f[2]).normalize(); if (!file.startsWith(to)) throw new IOException("bad path " + f[2]);
				if (!Files.exists(file) || !sum(Files.readAllBytes(file)).equals(f[0])) {
					byte[] b = read(zip, "META-INF/" + kind + "/" + f[2]); if (!sum(b).equals(f[0])) throw new IOException("damaged: " + f[2]);
					Files.createDirectories(file.getParent()); Path half = file.resolveSibling(file.getFileName() + ".part"); Files.write(half, b); Files.move(half, file, StandardCopyOption.REPLACE_EXISTING);
				}
				all.append(all.isEmpty() ? "" : ";").append(file.toString().replace('\\', '/'));
			}
		}
		Files.writeString(to.resolve("classpath.txt"), all);
	}

	private static byte[] read(ZipFile zip, String name) throws IOException { ZipEntry e = zip.getEntry(name); if (e == null) throw new IOException("not a server jar, " + name + " is missing"); try (InputStream in = zip.getInputStream(e)) { return in.readAllBytes(); } }

	private static String sum(byte[] b) throws NoSuchAlgorithmException { return HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(b)); }
}
