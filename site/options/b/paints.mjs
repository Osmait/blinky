// The paints of the card. `theme.css` has what each one does to the page.
export const PAINTS = [
    { id: "lilac", name: "Lilac", card: "#bba9ff", ink: "#1f1147" },
    { id: "butter", name: "Butter", card: "#ffd95a", ink: "#33260a" },
    { id: "sea", name: "Sea", card: "#0a5f8f", ink: "#ffffff" },
    { id: "pine", name: "Pine", card: "#0f4a3c", ink: "#e6f8dd" },
    { id: "brick", name: "Brick", card: "#a83018", ink: "#fff0e6" },
    { id: "chalk", name: "Chalk", card: "#e8ebee", ink: "#16181d" },
];

// Before anything is painted: the paint that was chosen in another page. Who likes the dark starts
// with a dark one.
export const early = "(()=>{let p;try{p=localStorage.getItem('blinky-paint')}catch{}" +
    "p??=matchMedia('(prefers-color-scheme: dark)').matches?'pine':'lilac';document.documentElement.dataset.paint=p})()";
