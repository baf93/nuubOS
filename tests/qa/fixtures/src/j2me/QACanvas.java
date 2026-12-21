import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Graphics;

public class QACanvas extends Canvas {
    private int tick;

    protected void paint(Graphics g) {
        tick++;
        int w = getWidth();
        int h = getHeight();
        g.setColor((tick * 37) & 0xffffff);
        g.fillRect(0, 0, w, h);
        g.setColor(0xffffff);
        g.fillRect((tick * 7) % w, (tick * 11) % h, w / 4, h / 4);
    }
}
