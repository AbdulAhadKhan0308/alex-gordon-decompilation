package org.alexgordon.terrain;

import android.hardware.input.InputManager;
import android.util.SparseIntArray;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;

/** Held controls are independent: releasing a thumb must not release a keyboard or gamepad. */
final class PlayInput implements InputManager.InputDeviceListener {
    private final SparseIntArray held=new SparseIntArray();
    private int padX,padY,stickX,stickY,stickDevice=-1;
    private boolean touchBoost,trigger;

    private boolean down(int key) { return held.indexOfKey(key)>=0; }

    int x() {
        int right=down(KeyEvent.KEYCODE_D) || down(KeyEvent.KEYCODE_DPAD_RIGHT) ? 1 : 0;
        int left=down(KeyEvent.KEYCODE_A) || down(KeyEvent.KEYCODE_DPAD_LEFT) ? 1 : 0;
        return Integer.signum(padX+stickX+right-left);
    }

    int y() {
        int below=down(KeyEvent.KEYCODE_S) || down(KeyEvent.KEYCODE_DPAD_DOWN) ? 1 : 0;
        int above=down(KeyEvent.KEYCODE_W) || down(KeyEvent.KEYCODE_DPAD_UP) ? 1 : 0;
        return Integer.signum(padY+stickY+below-above);
    }

    boolean boost() {
        return touchBoost || trigger || down(KeyEvent.KEYCODE_CTRL_LEFT) || down(KeyEvent.KEYCODE_CTRL_RIGHT) ||
                down(KeyEvent.KEYCODE_BUTTON_X) || down(KeyEvent.KEYCODE_BUTTON_R1) || down(KeyEvent.KEYCODE_BUTTON_R2);
    }

    void holdBoost(boolean pressed) { touchBoost=pressed; }

    // The simulation uses eight directions. Reject a small tilt on the minor axis when running straight.
    private static int axis(float value,float other,float deadZone) {
        if (Math.abs(value)<Math.max(deadZone,.42f*Math.abs(other))) return 0;
        return value<0 ? -1 : 1;
    }

    void steer(float x,float y) {
        padX=axis(x,y,.2f);
        padY=axis(y,x,.2f);
    }

    boolean key(KeyEvent event,boolean vertical,Runnable jump,Runnable menu) {
        int action=event.getAction(), code=event.getKeyCode();
        if (action!=KeyEvent.ACTION_DOWN && action!=KeyEvent.ACTION_UP) return false;
        boolean pressed=action==KeyEvent.ACTION_DOWN;
        boolean first=pressed && event.getRepeatCount()==0 && !down(code);
        boolean leap=false;
        switch (code) {
            case KeyEvent.KEYCODE_BUTTON_START: case KeyEvent.KEYCODE_P:
                if (first) menu.run();
                return true;
            case KeyEvent.KEYCODE_BUTTON_A: case KeyEvent.KEYCODE_SPACE:
                leap=true;
                break;
            case KeyEvent.KEYCODE_DPAD_UP:
                leap=!vertical && event.isFromSource(InputDevice.SOURCE_KEYBOARD) &&
                        !event.isFromSource(InputDevice.SOURCE_GAMEPAD);
                break;
            case KeyEvent.KEYCODE_DPAD_LEFT: case KeyEvent.KEYCODE_DPAD_RIGHT: case KeyEvent.KEYCODE_DPAD_DOWN:
            case KeyEvent.KEYCODE_A: case KeyEvent.KEYCODE_D: case KeyEvent.KEYCODE_W: case KeyEvent.KEYCODE_S:
            case KeyEvent.KEYCODE_CTRL_LEFT: case KeyEvent.KEYCODE_CTRL_RIGHT:
            case KeyEvent.KEYCODE_BUTTON_X: case KeyEvent.KEYCODE_BUTTON_R1: case KeyEvent.KEYCODE_BUTTON_R2:
                break;
            default: return false;
        }
        if (pressed && event.getRepeatCount()==0) held.put(code,event.getDeviceId());
        else if (!pressed) held.delete(code);
        if (first && leap) jump.run();
        return true;
    }

    private static float flat(InputDevice device,int axis) {
        InputDevice.MotionRange range=device==null ? null : device.getMotionRange(axis,InputDevice.SOURCE_JOYSTICK);
        return range==null ? .25f : Math.max(.25f,range.getFlat());
    }

    boolean motion(MotionEvent event) {
        if (!event.isFromSource(InputDevice.SOURCE_JOYSTICK)) return false;
        if (event.getActionMasked()==MotionEvent.ACTION_CANCEL) {
            onInputDeviceRemoved(event.getDeviceId());
            return true;
        }
        if (event.getActionMasked()!=MotionEvent.ACTION_MOVE) return false;
        float x=event.getAxisValue(MotionEvent.AXIS_HAT_X), y=event.getAxisValue(MotionEvent.AXIS_HAT_Y);
        if (x==0 && y==0) {
            x=event.getAxisValue(MotionEvent.AXIS_X);
            y=event.getAxisValue(MotionEvent.AXIS_Y);
        }
        InputDevice device=event.getDevice();
        stickX=axis(x,y,flat(device,MotionEvent.AXIS_X));
        stickY=axis(y,x,flat(device,MotionEvent.AXIS_Y));
        trigger=event.getAxisValue(MotionEvent.AXIS_RTRIGGER)>.5f || event.getAxisValue(MotionEvent.AXIS_GAS)>.5f;
        stickDevice=event.getDeviceId();
        return true;
    }

    void clear() {
        held.clear();
        padX=padY=stickX=stickY=0;
        touchBoost=trigger=false;
        stickDevice=-1;
    }

    @Override public void onInputDeviceRemoved(int id) {
        if (id==stickDevice) { stickX=stickY=0; trigger=false; stickDevice=-1; }
        for (int i=held.size()-1;i>=0;i--) if (held.valueAt(i)==id) held.removeAt(i);
    }
    @Override public void onInputDeviceChanged(int id) { onInputDeviceRemoved(id); }
    @Override public void onInputDeviceAdded(int id) {}
}
