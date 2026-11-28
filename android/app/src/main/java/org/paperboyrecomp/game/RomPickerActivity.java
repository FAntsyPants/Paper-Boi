package org.paperboyrecomp.game;

import android.app.Activity;
import android.content.Intent;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.view.Gravity;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.TextView;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.zip.CRC32;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;

/**
 * Opens first. If the ROM is already in the app's folder it goes straight to the game.
 * Otherwise it asks the player to choose their own Paperboy ROM file (Android's file picker),
 * checks it is the right ROM, copies it into the app's folder and starts the game.
 * (On Android 11 and later, file apps can't put files in an app's folder, so this is the
 * way in without a PC.)
 */
public class RomPickerActivity extends Activity {
    static final String ROM_NAME = "Paperboy (USA, Europe).md";
    static final long ROM_CRC32 = 0x0A44819BL;       /* same check as runtime/src/main.c */
    static final int MAX_SIZE = 4 << 20;
    static final int PICK = 1;

    private TextView message;

    private File romFile() {
        File dir = getExternalFilesDir(null);
        if (dir == null) dir = getFilesDir();
        return new File(dir, ROM_NAME);
    }

    private void startGame() {
        startActivity(new Intent(this, PaperboyActivity.class));
        finish();
    }

    @Override
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (romFile().isFile()) { startGame(); return; }

        float dp = getResources().getDisplayMetrics().density;
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER);
        box.setBackgroundColor(Color.BLACK);
        int pad = (int) (32 * dp);
        box.setPadding(pad, pad, pad, pad);

        TextView title = new TextView(this);
        title.setText("Paperboy");
        title.setTextColor(Color.WHITE);
        title.setTextSize(28);
        title.setGravity(Gravity.CENTER);
        box.addView(title);

        message = new TextView(this);
        message.setText("This app doesn't include the game. Choose your own copy of the "
                + "Paperboy (USA, Europe) Sega Genesis ROM file (a .zip is fine).\n"
                + "It is copied into the app once; you won't be asked again.");
        message.setTextColor(Color.LTGRAY);
        message.setTextSize(16);
        message.setGravity(Gravity.CENTER);
        message.setPadding(0, (int) (16 * dp), 0, (int) (24 * dp));
        box.addView(message);

        Button choose = new Button(this);
        choose.setText("Choose ROM file");
        choose.setOnClickListener(v -> {
            Intent pick = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            pick.addCategory(Intent.CATEGORY_OPENABLE);
            pick.setType("*/*");
            startActivityForResult(pick, PICK);
        });
        box.addView(choose);
        setContentView(box);
    }

    private static byte[] readAll(InputStream in) throws Exception {
        ByteArrayOutputStream buf = new ByteArrayOutputStream();
        byte[] chunk = new byte[65536];
        int n;
        while ((n = in.read(chunk)) > 0) {
            buf.write(chunk, 0, n);
            if (buf.size() > 4 * MAX_SIZE) throw new Exception("file too large");
        }
        return buf.toByteArray();
    }

    private static long crc(byte[] b) {
        CRC32 c = new CRC32();
        c.update(b);
        return c.getValue();
    }

    /* The ROM itself, or the file inside a .zip that is the right ROM. */
    private static byte[] findRom(byte[] file) throws Exception {
        if (crc(file) == ROM_CRC32) return file;
        if (file.length > 4 && file[0] == 'P' && file[1] == 'K') {
            try (ZipInputStream zip = new ZipInputStream(new java.io.ByteArrayInputStream(file))) {
                ZipEntry e;
                while ((e = zip.getNextEntry()) != null) {
                    if (e.isDirectory()) continue;
                    byte[] inner = readAll(zip);
                    if (inner.length <= MAX_SIZE && crc(inner) == ROM_CRC32) return inner;
                }
            }
        }
        return null;
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        if (request != PICK || result != RESULT_OK || data == null || data.getData() == null) return;
        Uri uri = data.getData();
        try (InputStream in = getContentResolver().openInputStream(uri)) {
            byte[] file = readAll(in);
            byte[] rom = findRom(file);
            if (rom == null) {
                message.setText(String.format(
                        "That file isn't the Paperboy (USA, Europe) Genesis ROM, or a .zip containing it "
                        + "(CRC32 %08X, expected %08X). Choose another file.", crc(file), ROM_CRC32));
                message.setTextColor(Color.rgb(255, 200, 64));
                return;
            }
            File out = romFile();
            File tmp = new File(out.getPath() + ".tmp");
            try (FileOutputStream fo = new FileOutputStream(tmp)) { fo.write(rom); }
            if (!tmp.renameTo(out)) throw new Exception("could not save the ROM");
            startGame();
        } catch (Exception e) {
            message.setText("Couldn't read that file: " + e.getMessage() + ". Choose another file.");
            message.setTextColor(Color.rgb(255, 200, 64));
        }
    }
}
