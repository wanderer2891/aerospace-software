function S = skew(v)
%SKEW Cross-product matrix: skew(v)*x == cross(v, x).
%#codegen
    S = [  0    -v(3)   v(2);
          v(3)    0    -v(1);
         -v(2)   v(1)    0  ];
end
