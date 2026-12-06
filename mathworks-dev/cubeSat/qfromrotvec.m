function q = qfromrotvec(phi)
%QFROMROTVEC Quaternion (scalar first) of a rotation vector phi, rad.
%#codegen
    phi = phi(:);
    a = norm(phi);
    if a < 1e-12
        q = [1; 0.5*phi];
        q = q / norm(q);
    else
        q = [cos(a/2); sin(a/2) * phi / a];
    end
end
