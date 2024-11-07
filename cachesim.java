import java.io.*;
import java.util.*;

public class cachesim {

    static Scanner traceFileScanner;

    private static class CacheAccess {

        boolean isStore;
        int address;
        int accessSize;
        byte data[];
    }

    public static void traceInit(String filename) {
        try {
            traceFileScanner = new Scanner(new File(filename));
        } catch (FileNotFoundException e) {
            System.err.println("Failed to open trace file: " + e.getMessage());
            System.exit(1);
        }
    }

    public static boolean traceFinished() {
        return !traceFileScanner.hasNextLine();
    }

    public static CacheAccess traceNextAccess() {
        String[] parts = traceFileScanner.nextLine().strip().split(" ");
        CacheAccess result = new CacheAccess();

        // Parse address and access size
        result.address = Integer.parseInt(parts[1].substring(2), 16);
        result.accessSize = Integer.parseInt(parts[2]);

        // Check access type
        if (parts[0].equals("store")) {
            result.isStore = true;

            // Read data
            result.data = new byte[result.accessSize];
            for (int i = 0; i < result.accessSize; i++) {
                result.data[i] = (byte) Integer.parseInt(
                    parts[3].substring(i * 2, 2 + i * 2),
                    16
                );
            }
        } else if (parts[0].equals("load")) {
            result.isStore = false;
        } else {
            System.err.println("Invalid trace file access type" + parts[0]);
            System.exit(1);
        }
        return result;
    }
    // Your code can go here (or anywhere in this class), including a `public static void main` method.
}
