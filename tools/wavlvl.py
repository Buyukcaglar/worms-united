"""Development helper: the peak level of a WAV file per 2 seconds:  wavlvl.py FILE"""
import array
import sys
import wave

w = wave.open(sys.argv[1])
a = array.array('h', w.readframes(w.getnframes()))
sec = 44100 * 2
print(w.getnframes() // 44100, 's:', [max((abs(x) for x in a[i:i + sec * 2:53]), default=0) for i in range(0, len(a), sec * 2)])
