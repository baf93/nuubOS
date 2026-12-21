import javax.microedition.lcdui.Display;
import javax.microedition.midlet.MIDlet;

/* Minimal MIDlet: a repainting canvas, so EMU-4 sees the picture change. */
public class QA extends MIDlet implements Runnable {
    private QACanvas canvas;

    public void startApp() {
        canvas = new QACanvas();
        Display.getDisplay(this).setCurrent(canvas);
        new Thread(this).start();
    }

    public void pauseApp() {
    }

    public void destroyApp(boolean unconditional) {
    }

    public void run() {
        while (true) {
            if (canvas != null) {
                canvas.repaint();
            }
            try {
                Thread.sleep(100);
            } catch (InterruptedException e) {
                return;
            }
        }
    }
}
