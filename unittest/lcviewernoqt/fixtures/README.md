# Cairo image fixture

`image-5x5.png` is an original, generated PNG made for this test. It is 5×5
straight RGBA8, all pixels transparent except (x,y), zero-based from top left:

| Coordinate | RGBA |
| --- | --- |
| (1,1) | 255, 0, 0, 128 |
| (2,1) | 0, 255, 0, 255 |
| (1,2) | 0, 0, 255, 255 |
| (2,2) | 255, 255, 255, 128 |

It has no third-party content. `testcairofactory.cpp` supplies independently
specified native-endian premultiplied ARGB words after one and two OVER draws.
