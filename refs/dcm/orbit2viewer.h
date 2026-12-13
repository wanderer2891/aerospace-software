/* orbit2viewer.h - data the orbit2viewer DCM exchanges with the sim.
 *
 * Written by the DCM developer. The sim's code does not know this struct:
 * refs/mmap reads refs/sim/config_mid1/config_esim, which names this header
 * and maps sim variables onto the fields below (by alias = field name), then
 * generates the mega struct (refs_shm_layout.h) and scheduler2.cpp around it.
 *
 * Rules for a DCM struct: plain C (it is included by C and C++ code), fixed
 * size, fields of arithmetic types or fixed-size arrays of them. A field's
 * element count must match the sim variable it is mapped to (checked when
 * refs starts).
 */
#ifndef DCM_ORBIT2VIEWER_H
#define DCM_ORBIT2VIEWER_H

typedef struct orbit2viewer_t {
    double r_eci[3];   /* position, ECI, m      <- orbitState.r_eci */
    double v_eci[3];   /* velocity, ECI, m/s    <- orbitState.v_eci */
    double alt;        /* altitude, m           <- orbitState.alt   */
    double lat;        /* geocentric lat, rad   <- orbitState.lat   */
    double lon;        /* longitude, rad        <- orbitState.lon   */
    double era;        /* Earth rotation angle  <- orbitState.era   */
} orbit2viewer_t;

#endif /* DCM_ORBIT2VIEWER_H */
