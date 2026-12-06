function q = qmult(p, r)
%QMULT Hamilton quaternion product q = p (x) r, scalar first.
%#codegen
    p = p(:);  r = r(:);
    q = [p(1)*r(1) - p(2:4).'*r(2:4);
         p(1)*r(2:4) + r(1)*p(2:4) + cross(p(2:4), r(2:4))];
end
