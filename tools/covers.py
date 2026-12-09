"""Album palette slots and GBA color encoding."""

COVERS = ("rayquaza", "charizard", "lucas", "cube")


def rgb15(hexcolor):
    rgb = int(hexcolor, 16)
    return (rgb >> 19) | ((rgb >> 11 & 31) << 5) | ((rgb >> 3 & 31) << 10)
