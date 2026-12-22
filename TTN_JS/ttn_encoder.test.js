// Run with node TTN_JS/ttn_encoder.test.js. Only ttn_encoder.js goes into TTN.
const fs = require("fs");
const source = fs.readFileSync(__dirname + "/ttn_encoder.js", "utf8");
const decode = Function(source + "\nreturn decodeUplink;")();

function check(fPort, bytes, expected, warning) {
  const result = decode({ fPort, bytes });
  if (JSON.stringify(result.data) !== JSON.stringify(expected) ||
      Boolean(result.warnings.length) !== Boolean(warning) || result.errors.length) {
    throw Error(JSON.stringify({fPort, bytes, result, expected}));
  }
}

check(1, [0, 1, 144, 1, 0, 100, 1, 255, 156], {Battery: 4, temp: 1, temp1: -1});
check(1, [129, 1, 0, 100], {temp1: 1});
check(1, [129, 0, 0, 0, 129, 2, 0, 50], {temp: 0, temp2: 0.5});
check(1, [1, 128, 0], {temp: -327.68});
check(1, [36, 0, 0, 128, 63, 37, 0, 0, 0, 0, 38, 0, 0, 128, 191],
      {acc_x: 1, acc_y: 0, acc_z: -1});
check(1, [39, 0, 125], {flame: 1.25});
check(1, [129], {}, true);
check(1, [1, 0], {}, true);
check(1, [127], {}, true);
check(2, [77, 2, 0], {});
check(2, [77, 2, 0, 15, 118, 8, 145], {});
check(2, [77, 2, 0, 15], {}, true);
check(2, [1, 0, 100], {}, true);
console.log("13 TAC decoder cases passed");
