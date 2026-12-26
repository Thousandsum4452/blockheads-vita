#!/bin/bash
# drag.sh X1 Y1 X2 Y2: one finger, slowly; then a picture
W=60 /tmp/b/t.sh "0:d1,$1,$2;0:w8;0:m1,$((($1+$3)/2)),$((($2+$4)/2));0:w8;0:m1,$3,$4;0:w12;0:u1,$3,$4;0:w20;0:p1"
