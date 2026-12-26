import java.io.ByteArrayOutputStream;
import java.security.SecureRandom;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.spec.GCMParameterSpec;
import javax.crypto.spec.SecretKeySpec;

/** JVM reference for the Android AES-GCM wire format. */
public final class KnowledgeCryptoInterop {
    public static void main(String[] args) throws Exception {
        byte[] input = System.in.readAllBytes();
        if (args.length != 1 || input.length < 32) System.exit(2);
        byte[] key = Arrays.copyOfRange(input, 0, 32);
        byte[] data = Arrays.copyOfRange(input, 32, input.length);
        byte[] nonce;
        if (args[0].equals("encrypt")) {
            nonce = new byte[12];
            new SecureRandom().nextBytes(nonce);
        } else if (args[0].equals("decrypt") && data.length >= 28) {
            nonce = Arrays.copyOfRange(data, 0, 12);
            data = Arrays.copyOfRange(data, 12, data.length);
        } else {
            System.exit(2);
            return;
        }
        Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(args[0].equals("encrypt") ? Cipher.ENCRYPT_MODE : Cipher.DECRYPT_MODE,
                    new SecretKeySpec(key, "AES"), new GCMParameterSpec(128, nonce));
        cipher.updateAAD("focus-knowledge-v1".getBytes(java.nio.charset.StandardCharsets.US_ASCII));
        byte[] result = cipher.doFinal(data);
        if (args[0].equals("encrypt")) System.out.write(nonce);
        System.out.write(result);
    }
}
