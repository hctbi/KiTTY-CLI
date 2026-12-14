"""Small libvterm-backed terminal screen assertion helper (test-only)."""
import ctypes

class Rect(ctypes.Structure):
    _fields_=[('start_row',ctypes.c_int),('end_row',ctypes.c_int),
              ('start_col',ctypes.c_int),('end_col',ctypes.c_int)]
class Screen:
    def __init__(self,rows=24,cols=80):
        self.lib=ctypes.CDLL('libvterm.so.0')
        self.lib.vterm_new.argtypes=[ctypes.c_int,ctypes.c_int]
        self.lib.vterm_new.restype=ctypes.c_void_p
        self.lib.vterm_obtain_screen.argtypes=[ctypes.c_void_p]
        self.lib.vterm_obtain_screen.restype=ctypes.c_void_p
        self.lib.vterm_screen_enable_altscreen.argtypes=[ctypes.c_void_p,ctypes.c_int]
        self.lib.vterm_screen_reset.argtypes=[ctypes.c_void_p,ctypes.c_int]
        self.lib.vterm_input_write.argtypes=[ctypes.c_void_p,ctypes.c_char_p,ctypes.c_size_t]
        self.lib.vterm_set_size.argtypes=[ctypes.c_void_p,ctypes.c_int,ctypes.c_int]
        self.lib.vterm_screen_get_text.argtypes=[ctypes.c_void_p,ctypes.c_void_p,ctypes.c_size_t,Rect]
        self.lib.vterm_screen_get_text.restype=ctypes.c_size_t
        self.lib.vterm_set_utf8.argtypes=[ctypes.c_void_p,ctypes.c_int]
        self.lib.vterm_free.argtypes=[ctypes.c_void_p]
        self.term=self.lib.vterm_new(rows,cols)
        self.lib.vterm_set_utf8(self.term,1)
        self.screen=self.lib.vterm_obtain_screen(self.term)
        self.lib.vterm_screen_enable_altscreen(self.screen,1)
        self.lib.vterm_screen_reset(self.screen,1)
        self.rows,self.cols=rows,cols
    def feed(self,data):
        self.lib.vterm_input_write(self.term,data,len(data))
    def resize(self,rows,cols):
        self.rows,self.cols=rows,cols
        self.lib.vterm_set_size(self.term,rows,cols)
    def text(self):
        buffer=ctypes.create_string_buffer(self.rows*self.cols*32)
        n=self.lib.vterm_screen_get_text(self.screen,buffer,len(buffer),Rect(0,self.rows,0,self.cols))
        return buffer.raw[:n].decode('utf-8',errors='replace')
    def close(self):
        self.lib.vterm_free(self.term)
