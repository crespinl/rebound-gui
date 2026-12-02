# Instructions for AI models to work on this repository

- This project is written in C++.
- Use modern C++ (20+) when possible : smart pointers, `std::ranges`, views, ...
- If you see bad practices code that is not related to what you are doing, you can notify the developper, but do not change it. Write good quality code nonetheless
- You may refactor the code if the developper asks for something similar to already existing code

## Project notes

This project aims to build a convenient GUI around REBOUND, the N-body integrator.
The goal is to be easier to use for people who don't want to write code for simulations, but it should not diminish scientific quality.
It should be possible to completly create a simulation in a graphical interface, to see/control the simulation in real time (or to control the speed), to
have different points of view, and to export it to a data format, a video format, and optionaly to code for the original REBOUND library.
