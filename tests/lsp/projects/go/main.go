package main

type point struct {
	x int
	y int
}

// Adds both sides.
func pointSum(p point) int {
	return p.x + p.y
}

func main() {
	here := point{x: 1, y: 2}
	_ = pointSum(here)
}
