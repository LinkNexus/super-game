type RGB8 = readonly [number, number, number];
export type RGBA = readonly [number, number, number, number];

const COLORS = {
  bullet: [255, 255, 0],
  enemy: [238, 75, 43],
  boss: [155, 93, 229],
  players: {
    main: [255, 255, 255],
    allies: [
      [191, 64, 191],
      [244, 162, 97],
      [233, 196, 106],
      [42, 157, 143],
      [69, 123, 157],
      [123, 44, 191],
      [242, 132, 182],
      [38, 70, 83],
    ],
  },
} as const;

function toNormalizedRGBA([r, g, b]: RGB8): RGBA {
  return [r / 255, g / 255, b / 255, 1];
}

function toStringRGB([r, g, b]: RGB8): string {
  return `rgb(${r}, ${g}, ${b})`;
}

export const STRING_COLORS = {
  bullet: toStringRGB(COLORS.bullet),
  enemy: toStringRGB(COLORS.enemy),
  boss: toStringRGB(COLORS.boss),
  players: {
    main: toStringRGB(COLORS.players.main),
    allies: COLORS.players.allies.map(toStringRGB),
  },
};

export const NORMALIZED_COLORS = {
  bullet: toNormalizedRGBA(COLORS.bullet),
  enemy: toNormalizedRGBA(COLORS.enemy),
  boss: toNormalizedRGBA(COLORS.boss),
  players: {
    main: toNormalizedRGBA(COLORS.players.main),
    allies: COLORS.players.allies.map(toNormalizedRGBA),
  },
  danger: (alpha: number = 1) => [1, 0, 0, alpha] as RGBA,
} as const;
